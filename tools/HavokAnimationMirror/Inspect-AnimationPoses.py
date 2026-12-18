"""Inspect an HKLib XML interleaved animation with an embedded reference skeleton.
Read-only forward kinematics; never creates a gameplay animation or changes timing.
Python standard library plus Pillow for an optional contact sheet.
"""
import argparse, hashlib, json, math, pathlib, xml.etree.ElementTree as ET

def field(record, name):
    f=record.find(f"field[@name='{name}']")
    if f is None or len(f)!=1: raise ValueError('Missing field '+name)
    return f[0]
def vec(record,name): return [float(v.get('dec')) for v in field(record,name)]
def qm(a,b):
    x,y,z,w=a;X,Y,Z,W=b
    return [w*X+x*W+y*Z-z*Y,w*Y-x*Z+y*W+z*X,w*Z+x*Y-y*X+z*W,w*W-x*X-y*Y-z*Z]
def rotate(q,v):
    out=qm(qm(q,[*v,0]),[-q[0],-q[1],-q[2],q[3]])
    return out[:3]
def transform(rec):
    t,q,s=vec(rec,'translation')[:3],vec(rec,'rotation'),vec(rec,'scale')[:3]
    norm=math.sqrt(sum(v*v for v in q))
    if abs(norm-1)>0.002:raise ValueError('Non-unit rotation')
    if not all(math.isfinite(v) for v in t+q+s):raise ValueError('Non-finite transform')
    return t,[v/norm for v in q],s
def inspect(path):
    root=ET.parse(path).getroot();types={x.get('id'):x.find('name').get('value') for x in root.findall('type')}
    def obj(name):
        found=[x.find('record') for x in root.findall('object') if types[x.get('typeid')]==name]
        if len(found)!=1:raise ValueError('Expected exactly one '+name)
        return found[0]
    a=obj('hkaInterleavedUncompressedAnimation');s=obj('hkaSkeleton');b=obj('hkaAnimationBinding')
    duration=float(field(a,'duration').get('dec'));tracks=int(field(a,'numberOfTransformTracks').get('value'))
    names=[field(x,'name').get('value') for x in field(s,'bones')];parents=[int(x.get('value')) for x in field(s,'parentIndices')]
    reference=[transform(x) for x in field(s,'referencePose')];indices=[int(x.get('value')) for x in field(b,'transformTrackToBoneIndices')]
    raw=field(a,'transforms');frames=len(raw)//tracks
    if len(raw)%tracks or frames<2 or len(indices)!=tracks or len(set(indices))!=tracks:raise ValueError('Invalid frame/track binding')
    if len(parents)!=len(names) or len(reference)!=len(names) or not all(0<=i<len(names) for i in indices):raise ValueError('Invalid skeleton binding')
    for i,p in enumerate(parents):
        if p>=i or p < -1:raise ValueError('Unsupported hierarchy order/cycle')
    samples=[]
    for f in range(frames):
        local=list(reference)
        for track,bone in enumerate(indices):local[bone]=transform(raw[f*tracks+track])
        world=[]
        for i,(t,q,z) in enumerate(local):
            parent=parents[i]
            if parent<0:world.append((t,q,z));continue
            pt,pq,ps=world[parent];off=rotate(pq,[t[j]*ps[j] for j in range(3)])
            world.append(([pt[j]+off[j] for j in range(3)],qm(pq,q),[ps[j]*z[j] for j in range(3)]))
        samples.append({'frame':f,'time':duration*f/(frames-1),'positions':[v[0] for v in world]})
    return {'schema':'EldenNR.InterleavedPoseInspection.v1','status':'PASS','input':str(path),'inputSha256':hashlib.sha256(path.read_bytes()).hexdigest(),'duration':duration,'frames':frames,'tracks':tracks,'boneNames':names,'parents':parents,'samples':samples,'scope':'Skeleton FK of sampled XML; no weapon geometry, enemy pose, root-motion extraction, or gameplay verification'}
def preview(result,output,times):
    from PIL import Image,ImageDraw
    names=result['boneNames'];parents=result['parents'];panels=[]
    # Body/arms/legs only. Helpers, cloth and fingers obscure the silhouette.
    tokens=('Pelvis','Spine','Neck','Head','Clavicle','UpperArm','Forearm','Hand','Thigh','Calf','Foot')
    selected=[i for i,n in enumerate(names) if any(x.lower() in n.lower() for x in tokens) and not any(x.lower() in n.lower() for x in ('twist','target','finger','end','nub','cloth'))]
    samples=[min(result['samples'],key=lambda x:abs(x['time']-t)) for t in times]
    points=[s['positions'][i] for s in samples for i in selected]
    mins=[min(p[j] for p in points) for j in range(3)];maxs=[max(p[j] for p in points) for j in range(3)]
    size=(340,330);canvas=Image.new('RGB',(size[0]*4,size[1]*math.ceil(len(samples)/4)),(246,246,246));d=ImageDraw.Draw(canvas)
    scale=min(125/max(1,maxs[0]-mins[0]),125/max(1,maxs[2]-mins[2]),240/max(1,maxs[1]-mins[1]))
    for ix,s in enumerate(samples):
        ox=(ix%4)*size[0];oy=(ix//4)*size[1];d.text((ox+10,oy+8),f"t={s['time']:.3f}s / frame {s['frame']}",fill=(0,0,0))
        for view,axis in enumerate((0,2)):
            def proj(p):return (ox+view*170+85+(p[axis]-(mins[axis]+maxs[axis])/2)*scale,oy+285-(p[1]-mins[1])*scale)
            d.text((ox+view*170+15,oy+28),'front XY' if axis==0 else 'side ZY',fill=(80,80,80))
            for i in selected:
                parent=parents[i]
                while parent>=0 and parent not in selected:parent=parents[parent]
                if parent>=0:d.line([proj(s['positions'][i]),proj(s['positions'][parent])],fill=(80,80,80),width=3)
                if 'hand' in names[i].lower():
                    x,y=proj(s['positions'][i]);color=(220,40,40) if names[i].startswith('R') else (30,80,210);d.ellipse((x-4,y-4,x+4,y+4),fill=color)
        d.rectangle((ox,oy,ox+339,oy+329),outline=(190,190,190))
    canvas.save(output)
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--xml',required=True);ap.add_argument('--output',required=True);ap.add_argument('--preview');ap.add_argument('--times',default='0,0.3,0.6,0.9,1.2,1.333,1.5,1.733,2,2.3,2.7,3.3');a=ap.parse_args()
    source=pathlib.Path(a.xml).resolve();out=pathlib.Path(a.output).resolve()
    if out==source:raise ValueError('Input is read-only')
    result=inspect(source);out.parent.mkdir(parents=True,exist_ok=True);out.write_text(json.dumps(result,indent=2),encoding='utf-8')
    if a.preview:preview(result,pathlib.Path(a.preview),[float(x) for x in a.times.split(',')])
    print(json.dumps({k:result[k] for k in ('status','frames','tracks','duration','inputSha256','scope')}))
if __name__=='__main__':main()
