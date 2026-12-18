"""Read-only FLVER dummy FK from decoded animation samples (requires NumPy)."""
import argparse,json,math
from pathlib import Path
import numpy as np

def sample(animation,samples,model):
    names=animation['names'];parents=animation['parents'];tracks={t['bone']:t for t in samples['tracks']}
    def matrix(pos,q,scale):
        x,y,z,w=q; m=np.eye(4)
        m[:3,:3]=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])@np.diag(scale[:3])
        m[:3,3]=pos[:3];return m
    def world(local,par):
        out={};active=set()
        def get(n):
            if n in out:return out[n]
            if n in active:raise ValueError('Cyclic hierarchy')
            active.add(n);out[n]=get(par[n])@local[n]if par[n]>=0 else local[n];active.remove(n);return out[n]
        return [get(n)for n in range(len(local))]
    local=[matrix(p['translation'],p['rotation'],p['scale'])for p in animation['referencePoses']]
    ref=world(local,parents)
    fm=world([np.array(n['localMatrix']).reshape(4,4).T for n in model['nodes']],[n['parent']for n in model['nodes']])
    frames=[]
    for frame in range(animation['numFrames']):
        frames.append(world([matrix(tracks[n]['samples'][frame]['pos'],tracks[n]['samples'][frame]['rot'],tracks[n]['samples'][frame]['scale'])if n in tracks else local[n]for n in range(len(names))],parents))
    paths=[]
    for idx,d in enumerate(model['dummies']):
        name=model['nodes'][d['attach']]['name'] if d['attach']>=0 else '(unskinned)'
        bone=names.index(name) if d['attach']>=0 else None
        reference=ref[bone] if bone is not None else np.eye(4)
        gap=float(np.max(np.abs(reference-fm[d['attach']]))) if bone is not None else 0
        if gap>=.002:raise ValueError(('Reference mismatch',name,gap))
        container=fm[d['parent']]if d['parent']>=0 else np.eye(4)
        point=np.linalg.solve(reference,container@np.array([*d['position'],1.]))
        forward=np.array([*d.get('forward',[0,0,1]),0.]);up=np.array([*d.get('up',[0,1,0]),0.])
        if np.linalg.norm(forward[:3])<.01:forward=np.array([0.,0.,1.,0.])
        if np.linalg.norm(up[:3])<.01:up=np.array([0.,1.,0.,0.])
        lf=np.linalg.solve(reference,container@forward);lu=np.linalg.solve(reference,container@up)
        rows=[];angles=[]
        for frame,pose in enumerate(frames):
            mat=pose[bone] if bone is not None else np.eye(4)
            pos=(mat@point)[:3];z=(mat@lf)[:3];y=(mat@lu)[:3];z/=np.linalg.norm(z)
            x=np.cross(y,z)
            if np.linalg.norm(x)<1e-6:raise ValueError(('Degenerate dummy orientation',d['id']))
            x/=np.linalg.norm(x);y=np.cross(z,x);rot=np.column_stack((x,y,z))
            pitch=math.asin(float(np.clip(-rot[1,2],-1,1)))
            yaw=math.atan2(rot[0,2],rot[2,2]);roll=math.atan2(rot[1,0],rot[1,1])
            angles.append([pitch,yaw,roll]);rows.append(dict(frame=frame,time=frame*animation['frameDuration'],position=pos.astype(np.float32).tolist()))
        unwrapped=np.unwrap(np.array(angles),axis=0)*180/math.pi
        for row,angle in zip(rows,unwrapped):row['rotationYXZ']=angle.astype(np.float32).tolist()
        if not np.isfinite(unwrapped).all():raise ValueError('Non-finite path')
        paths.append(dict(dummy=d['id'],dummyIndex=d.get('index',idx),boneName=name,skeletonBone=bone,referenceMatrixMaxError=gap,samples=rows))
    return dict(status='SOURCE_ATTACHMENT_PATHS_SAMPLED',frames=animation['numFrames'],paths=paths,rotationConvention='degrees; yaw(Y), pitch(X), roll(Z); renderer convention requires visual verification',gameplayVerified=False)

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('--animation',required=True);ap.add_argument('--samples',required=True);ap.add_argument('--model',required=True);ap.add_argument('--output',required=True);a=ap.parse_args()
    out=Path(a.output)
    if out.exists():raise ValueError('Output exists')
    load=lambda p:json.loads(Path(p).read_text(encoding='utf-8-sig'))
    result=sample(load(a.animation),load(a.samples),load(a.model));out.write_text(json.dumps(result,indent=2),encoding='utf8');print('PATHS',len(result['paths']),'FRAMES',result['frames'])
