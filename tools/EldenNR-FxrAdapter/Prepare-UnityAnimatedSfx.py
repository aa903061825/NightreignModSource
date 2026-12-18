"""Prepare exact Unity skinned SFX for the existing NR rig/model/HKA writers.

The caller pins the actual Transform samples and names both source and target
attachment bones. Local animation, source mesh channels and bind poses come
from the identified source objects; only the declared basis and scale change.
"""
import argparse,base64,hashlib,importlib.util,json,pathlib
import numpy as np

helper=pathlib.Path(__file__).resolve().parent.parent/'HavokAnimationMirror/Import-UnityTransformAnimation.py'
sp=importlib.util.spec_from_file_location('unity_transform_import',helper)
u=importlib.util.module_from_spec(sp);sp.loader.exec_module(u)

def check(b,text):
 if not b:raise ValueError(text)
def load(pin):return u.read(u.pin(pin))
def matrix(v):
 m=np.eye(4);m[:3,:3]=u.matrix(v[3:7])@np.diag(v[7:]);m[:3,3]=v[:3];return m
def channels(fields):
 check(fields['m_MeshCompression']==0 and not fields['m_StreamData']['path'],'Inline uncompressed source mesh required')
 v=fields['m_VertexData'];n=v['m_VertexCount'];chs=v['m_Channels'];data=base64.b64decode(v['m_DataSize'])
 formats={0:('<f4',4),1:('<f2',2),2:('u1',1),10:('<u4',4)};strides={}
 for c in chs:
  if not c['dimension']:continue
  check(c['format'] in formats,'Unsupported actual source vertex format')
  strides[c['stream']]=max(strides.get(c['stream'],0),c['offset']+formats[c['format']][1]*c['dimension'])
 check(sorted(strides)==list(range(len(strides))),'Noncontiguous source streams')
 offsets={};at=0
 for s in sorted(strides):offsets[s]=at;at=(at+strides[s]*n+15)&~15
 check(at==len(data),'Source vertex data span differs')
 out={}
 for i,c in enumerate(chs):
  if not c['dimension']:continue
  dt,size=formats[c['format']];out[i]=np.ndarray((n,c['dimension']),dt,buffer=data,offset=offsets[c['stream']]+c['offset'],strides=(strides[c['stream']],size)).copy()
  check(np.isfinite(out[i]).all(),'Nonfinite source channel')
 for c,d in [(0,3),(1,3),(2,4),(3,4),(4,2),(12,4),(13,4)]:check(c in out and out[c].shape==(n,d),'Missing explicit source skin/render channel')
 check(np.issubdtype(out[3].dtype,np.integer) and out[3].max()<=255,'Source color must be exact UNorm8')
 ib=fields['m_IndexBuffer'];ib=bytes(ib) if isinstance(ib,list) else base64.b64decode(ib);dt='<u2' if fields['m_IndexFormat']==0 else '<u4';indices=[]
 for s in fields['m_SubMeshes']:
  check(s['topology']==0 and s['indexCount']%3==0,'Only explicit triangle source topology supported')
  q=np.frombuffer(ib,dt,count=s['indexCount'],offset=s['firstByte']).astype('int64')+s['baseVertex']
  check((q>=0).all() and (q<n).all(),'Source index outside vertices');indices.extend(q.tolist())
 return out,indices

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--request',required=True);r=u.read(ap.parse_args().request)
 check(r['schema']=='EldenNR.UnityAnimatedSfxPreparation.v1','Wrong schema')
 animationOnly=r.get('animationOnly',False)
 check(type(animationOnly) is bool,'animationOnly must be an explicit boolean')
 actor=load(r['actor']);meta=load(r['worldMetadata']);weapons=load(r['weaponMetadata']);out=pathlib.Path(r['output']).resolve()
 check(not out.exists(),'Fresh output directory required')
 B=np.asarray(r['basis'],dtype=float).reshape(3,3);scale=float(r['translationScale']);H=np.eye(4);H[:3,:3]=B*scale
 check(np.allclose(B@B.T,np.eye(3),atol=1e-9) and np.linalg.det(B)>0 and np.isfinite(scale) and scale>0,'Proper orthogonal basis and positive scale required')
 check(meta['schema']=='EldenNR.UnityTargetWorldFrames.v1' and meta['frames']==weapons['frames'] and meta['fps']==weapons['fps'],'Incompatible actual sampled timelines')
 frames=meta['frames'];duration=meta['duration']
 def world(pin,n):
  a=np.frombuffer(u.pin(pin).read_bytes(),'<f4');check(a.size==frames*n*10,'Pinned frame shape differs');return a.reshape(frames,n,10).astype(float)
 sw=world(r['sourceWorld'],len(meta['sourceBoneNames']));tw=world(r['targetWorld'],len(meta['targetBoneNames']))
 check(r['sourceWorld']['sha256']==meta['sourceSha256'] and r['targetWorld']['sha256']==meta['targetSha256'],'Frame metadata hashes differ')
 ledger=[];prepared=[]
 check(len(r['weapons'])>0 and len({x['name'] for x in r['weapons']})==len(r['weapons']),'Explicit unique weapon selection required')
 for selected in r['weapons']:
  name=selected['name'];a=[w for w in actor['weapons'] if w['name']==name];z=[w for w in weapons['weapons'] if w['name']==name]
  check(len(a)==len(z)==1,'Ambiguous source weapon');a=a[0];z=z[0];nodes=a['nodes'];parents=[n['parent'] for n in nodes]
  check(len(nodes)<=256 and parents[0]==-1 and all(-1<=p<i for i,p in enumerate(parents)) and parents.count(-1)==1,'Ordered single-root source rig required')
  names=[n['name'] for n in nodes];check(names==z['boneNames'] and parents==z['parents'],'Source rig differs from sampled rig');names[0]='Master'
  check(len(set(names))==len(names),'Remaining source node names must be unique')
  fworld=world(selected['sourceWorld'],len(nodes));local=load(selected['localSamples']);check(local['schema']=='EldenNR.SampledTransforms.v1' and local['frames']==frames and local['boneIndices']==list(range(len(nodes))) and abs(local['duration']-duration)<1e-6,'Source sample binding/timing differs')
  check(selected['sourceWorld']['sha256']==z['sourceWorldSha256'] and selected['localSamples']['sha256']==z['sampleSha256'],'Sample metadata hashes differ')
  si=meta['sourceBoneNames'].index(selected['sourceHand']);ti=meta['targetBoneNames'].index(selected['targetHand'])
  expectedSlot=selected['sourceAttachment'];check(z['attachment']==expectedSlot and actor['bindings'][expectedSlot] in range(len(meta['sourceBoneNames'])),'Actual source slot identity differs')
  l=np.asarray(local['transforms']).reshape(frames,len(nodes),10);rest=np.asarray(z['referencePose'],dtype=float);check(np.isfinite(l).all(),'Nonfinite source samples')
  def basis(v):
   q=np.array(v,copy=True);q[...,:3]=v[...,:3]@B.T*scale;q[...,3:7]=u.quaternion(B@u.matrix(v[...,3:7])@B.T);return q
  nl=basis(l);nr=basis(rest)
  nl[:,0,:3]=tw[:,ti,:3]+(fworld[:,0,:3]-sw[:,si,:3])@B.T*scale
  nl[:,0,3:7]=u.quaternion(B@u.matrix(fworld[:,0,3:7])@B.T);nl[:,0,7:]=fworld[:,0,7:]
  nw=u.fk(nl,parents);desired=basis(fworld);desired[:,:,:3]=tw[:,ti,None,:3]+(fworld[:,:,:3]-sw[:,si,None,:3])@B.T*scale
  pe=float(np.max(np.abs(nw[:,:,:3]-desired[:,:,:3])));re=float(np.max(np.abs(u.matrix(nw[:,:,3:7])-u.matrix(desired[:,:,3:7]))))
  check(pe<3e-6 and re<3e-6,'Whole-root native/source FK correspondence differs')
  if animationOnly:
   # Reuse the exact original rig instead of reopening or rewriting geometry.
   rig=load(selected['existingRigSpec'])
   expectedRig=dict(schema='EldenNR.SourceRig.v1',skeletonName=selected['skeletonName'],nodes=[dict(name=names[i],parent=parents[i],localMatrix=matrix(nr[i]).reshape(-1).tolist()) for i in range(len(nodes))])
   check(rig==expectedRig,'Existing native rig identity/reference transforms differ')
   d=out/name;d.mkdir(parents=True)
   u.save(d/'animation-samples.json',dict(schema='EldenNR.SampledTransforms.v1',duration=duration,frames=frames,boneIndices=list(range(len(nodes))),transforms=nl.astype('float32').reshape(-1,10).tolist()))
   (d/'target-world.f32').write_bytes(nw.astype('<f4').tobytes())
   prepared.append(dict(name=name,skeletonName=selected['skeletonName'],sourceAttachment=expectedSlot,sourceHand=selected['sourceHand'],targetHand=selected['targetHand'],nodes=len(nodes),frames=frames,duration=duration,maxPositionFkError=pe,maxRotationFkMatrixError=re,sourceIndexToNativeName=names,output=str(d),animationOnly=True,existingRigSpec=selected['existingRigSpec'],rigReferenceExact=True,geometryRebuilt=False))
   ledger.extend([selected['sourceWorld'],selected['localSamples'],selected['existingRigSpec']])
   continue
  ref=u.fk(rest[None],parents)[0];meshes=[];meshRecords=[];skinError=0
  needed=[m for m in a['meshes'] if m['palette'] and any(mat['visible'] for mat in m['materials'])]
  check(set(selected['meshes'])=={m['name'] for m in needed},'Explicit source render mesh selection differs')
  for m in needed:
   pin=selected['meshes'][m['name']];f=load(pin['fields']);raw=u.pin(pin['raw']);check(pin['raw']['sha256']==m['source']['sha256'] and f['m_Name']==m['source']['name'],'Original native mesh identity differs')
   v,indices=channels(f);palette=np.asarray(m['palette']);w=v[12].astype(float);bi=v[13].astype(int)
   check(w.min()>=0 and np.max(np.abs(w.sum(1)-1))<2e-6 and bi.min()>=0 and bi.max()<len(palette),'Invalid real source weights/palette')
   check(np.max(np.abs(u.matrix(ref[m['node'],3:7])-np.eye(3)))<1e-6 and np.max(np.abs(ref[m['node'],:3]))<1e-6 and np.max(np.abs(ref[m['node'],7:]-1))<1e-6,'Nonidentity mesh carrier requires explicit transport support')
   bp=np.asarray(m['bindposes']).reshape(-1,4,4);bindError=max(np.max(np.abs(matrix(ref[b])@bp[k]-matrix(ref[m['node']]))) for k,b in enumerate(palette));check(bindError<1e-5,'Source bindpose/prefab rig mismatch')
   pos=v[0].astype(float)@B.T*scale;normal=v[1].astype(float)@B.T;tangent=v[2].astype(float);tangent[:,:3]=tangent[:,:3]@B.T
   verts=[]
   for j in range(len(pos)):
    lanes=[k for k in range(4) if w[j,k]>0];verts.append(dict(p=pos[j].tolist(),n=normal[j].tolist(),uv=v[4][j].astype(float).tolist(),tangent=tangent[j].tolist(),bones=palette[bi[j,lanes]].tolist(),weights=w[j,lanes].tolist(),color=v[3][j].astype(int).tolist(),sourceAdditionalUv=[v[k][j].astype(float).tolist() for k in [5,6] if k in v]))
   # All vertices at representative selected source times, independent of the
   # target writer. This checks attachment transport as well as internal skin.
   inv=np.array([np.linalg.inv(matrix(basis(ref)[b])) for b in palette]);pv=np.column_stack((pos,np.ones(len(pos))));sv=np.column_stack((v[0],np.ones(len(pos))))
   for frame in sorted(set([0,frames//4,frames//2,3*frames//4,frames-1])):
    native=np.zeros((len(pos),3));source=np.zeros_like(native)
    for k in range(4):
     nt=np.array([matrix(nw[frame,b]) for b in palette])@inv;st=np.array([matrix(fworld[frame,b]) for b in palette])@bp
     native+=np.einsum('nij,nj->ni',nt[bi[:,k]],pv)[:,:3]*w[:,k,None];source+=np.einsum('nij,nj->ni',st[bi[:,k]],sv)[:,:3]*w[:,k,None]
    transported=tw[frame,ti,:3]+(source-sw[frame,si,:3])@B.T*scale
    skinError=max(skinError,float(np.max(np.abs(native-transported))))
   check(skinError<4e-6,'Prepared source/native weighted skin correspondence differs')
   meshes.append(dict(name=m['name'],vertices=verts,indices=indices));meshRecords.append(dict(name=m['name'],source=m['source'],fields=pin['fields'],vertices=len(verts),triangles=len(indices)//3,maxBindMatrixError=bindError,weightLaneCounts=np.bincount((w>0).sum(1),minlength=5).tolist(),sourceVertexColorsRetained=True,sourceAdditionalUvRetainedForConsumerReview=True))
   ledger.extend([pin['fields'],pin['raw']])
  d=out/name;d.mkdir(parents=True)
  u.save(d/'geometry.json',dict(nodeNames=names,meshes=meshes))
  u.save(d/'rig-spec.json',dict(schema='EldenNR.SourceRig.v1',skeletonName=selected['skeletonName'],nodes=[dict(name=names[i],parent=parents[i],localMatrix=matrix(nr[i]).reshape(-1).tolist()) for i in range(len(nodes))]))
  u.save(d/'animation-samples.json',dict(schema='EldenNR.SampledTransforms.v1',duration=duration,frames=frames,boneIndices=list(range(len(nodes))),transforms=nl.astype('float32').reshape(-1,10).tolist()))
  (d/'target-world.f32').write_bytes(nw.astype('<f4').tobytes());prepared.append(dict(name=name,skeletonName=selected['skeletonName'],sourceAttachment=expectedSlot,sourceHand=selected['sourceHand'],targetHand=selected['targetHand'],nodes=len(nodes),frames=frames,duration=duration,maxPositionFkError=pe,maxRotationFkMatrixError=re,maxRepresentativeSourceSkinError=skinError,meshes=meshRecords,sourceIndexToNativeName=names,output=str(d)))
  ledger.extend([selected['sourceWorld'],selected['localSamples']])
 ledger.extend([r[k] for k in ['actor','worldMetadata','weaponMetadata','sourceWorld','targetWorld']])
 for p in ledger:u.pin(p)
 u.save(out/'readback.json',dict(status='UNITY_ANIMATED_SFX_PREPARATION_PASS',basis=r['basis'],translationScale=scale,root='Actor root with identity FXR transform; whole-root HKX attachment transport; no extra runtime hand-follow',weapons=prepared,inputs=ledger,gameplay='NOT_RUN',limits=['Declared target skeleton hand positions and source world rotations; no inferred IK','Additional source UVs require actual shader consumer review','Native four-weight byte quantization is verified by the following model writer']))
 print('UNITY_ANIMATED_SFX_PREPARATION_PASS',len(prepared))
if __name__=='__main__':main()
