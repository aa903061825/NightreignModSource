"""Blend an inspected interleaved HKLib animation tail into a same-rig pose.

Consumes hash-locked sampled XML, never decompresses or guesses an animation.
Keeps frame count, duration, annotations, bindings and extracted motion. Missing
donor tracks use the donor's embedded reference pose. Output is standalone NR.
"""
import argparse, copy, hashlib, importlib.util, json, math, pathlib, struct, subprocess
import xml.etree.ElementTree as ET

HERE=pathlib.Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('hk',HERE/'Bake-AnimationMirror.py')
hk=importlib.util.module_from_spec(spec);spec.loader.exec_module(hk)
field=hk.field
def sha(p):return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
def obj(root,types,name):
    found=[o.find('record') for o in root.findall('object') if types[o.get('typeid')]==name]
    if len(found)!=1:raise ValueError('Expected exactly one '+name)
    return found[0]
def values(record,name):return [float(x.get('dec')) for x in field(record,name)]
def setreal(e,v):
    v=struct.unpack('<f',struct.pack('<f',v))[0]
    e.set('dec',format(v,'.17g'));e.set('hex','#'+struct.pack('>d',v).hex())

def exactreal(e):
    return struct.unpack('>d',bytes.fromhex(e.get('hex')[1:]))[0] if e.get('hex','').startswith('#') else float(e.get('dec'))
def slerp(a,b,t):
    def unit(q):
        n=math.sqrt(sum(x*x for x in q))
        if abs(n-1)>.002:raise ValueError('Non-unit quaternion')
        return [x/n for x in q]
    a,b=unit(a),unit(b);dot=sum(x*y for x,y in zip(a,b))
    if dot<0:b=[-x for x in b];dot=-dot
    if dot>.9995:return unit([x+(y-x)*t for x,y in zip(a,b)])
    theta=math.acos(min(1,dot));return [(math.sin((1-t)*theta)*x+math.sin(t*theta)*y)/math.sin(theta) for x,y in zip(a,b)]
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--request',required=True);args=ap.parse_args()
    c=json.loads(pathlib.Path(args.request).read_text(encoding='utf-8-sig'))
    curve=c.get('blendCurve','smoothstep')
    if curve not in ('smoothstep','smootherstep'):raise ValueError('Unknown blendCurve')
    extra=c.get('extraTailFrames',0)
    if isinstance(extra,bool) or not isinstance(extra,int) or extra<0:raise ValueError('extraTailFrames must be a nonnegative integer')
    for name in ['input','donor','registry']:
        if sha(c[name])!=c[name+'Sha256']:raise ValueError('Stale '+name)
    out=pathlib.Path(c['output']);work=pathlib.Path(c['work'])
    if out.exists() or work.exists():raise ValueError('Fresh output/work required')
    root,types,_=hk.load_xml(pathlib.Path(c['input']));dr,dt,_=hk.load_xml(pathlib.Path(c['donor']))
    a=obj(root,types,'hkaInterleavedUncompressedAnimation');b=obj(root,types,'hkaAnimationBinding');s=obj(root,types,'hkaSkeleton')
    da=obj(dr,dt,'hkaInterleavedUncompressedAnimation');db=obj(dr,dt,'hkaAnimationBinding');ds=obj(dr,dt,'hkaSkeleton')
    names=lambda r:[field(x,'name').get('value') for x in field(r,'bones')]
    if names(s)!=names(ds) or [x.get('value') for x in field(s,'parentIndices')]!=[x.get('value') for x in field(ds,'parentIndices')]:raise ValueError('Donor rig differs')
    tracks=int(field(a,'numberOfTransformTracks').get('value'));raw=field(a,'transforms');frames=len(raw)//tracks;duration=float(field(a,'duration').get('dec'))
    dtracks=int(field(da,'numberOfTransformTracks').get('value'));draw=field(da,'transforms');dframes=len(draw)//dtracks;ddur=float(field(da,'duration').get('dec'))
    if len(raw)%tracks or len(draw)%dtracks:raise ValueError('Bad frame layout')
    original_frames=frames;extension=None
    if extra:
        source_duration=exactreal(field(a,'duration'));step=source_duration/(frames-1)
        floats=field(a,'floats');float_tracks=int(field(a,'numberOfFloatTracks').get('value'))
        if len(floats)!=frames*float_tracks:raise ValueError('Bad float frame layout')
        last_pose=[copy.deepcopy(x) for x in list(raw)[-tracks:]]
        last_float=[copy.deepcopy(x) for x in list(floats)[-float_tracks:]] if float_tracks else []
        for _ in range(extra):
            raw.extend(copy.deepcopy(last_pose));floats.extend(copy.deepcopy(last_float))
        raw.set('count',str(len(raw)));floats.set('count',str(len(floats)))
        frames+=extra;setreal(field(a,'duration'),step*(frames-1));duration=exactreal(field(a,'duration'))
        motion=obj(root,types,'hkaDefaultAnimatedReferenceFrame')
        samples=field(motion,'referenceFrameSamples')
        if len(samples)!=original_frames or abs(exactreal(field(motion,'duration'))-source_duration)>1e-5:
            raise ValueError('Tail extension requires the same sampled pose/root timeline')
        last_root=copy.deepcopy(samples[-1])
        for _ in range(extra):samples.append(copy.deepcopy(last_root))
        samples.set('count',str(len(samples)));setreal(field(motion,'duration'),duration)
        drift=max(abs(source_duration*f/(original_frames-1)-duration*f/(frames-1)) for f in range(original_frames))
        if drift>1e-5:raise ValueError('Tail extension changes source sample timestamps')
        extension=dict(framesAdded=extra,sourceFrames=original_frames,sourceDuration=source_duration,
                       outputFrames=frames,outputDuration=duration,maxSourceTimestampDrift=drift,
                       appendedUnselectedPose='source last frame',appendedRoot='source last sample before optional deceleration')
    indices=[int(x.get('value')) for x in field(b,'transformTrackToBoneIndices')]
    di=[int(x.get('value')) for x in field(db,'transformTrackToBoneIndices')]
    if len(indices)!=tracks or len(set(indices))!=tracks:raise ValueError('Bad bindings')
    bone_names=names(s)
    selected=c.get('blendBones')
    if selected is not None:
        if not isinstance(selected,list) or not selected or any(not isinstance(n,str) for n in selected) or len(set(selected))!=len(selected):
            raise ValueError('blendBones requires a nonempty unique list of bone names')
        for name in selected:
            if name not in bone_names or bone_names.index(name) not in indices:
                raise ValueError('blendBones requires an animated source bone: '+name)
        selected_indices={bone_names.index(n) for n in selected}
    else:selected_indices=set(indices)
    start,end=float(c['blendStart']),float(c['blendEnd'])
    if not 0<=start<end<=duration or not 0<=c['donorTime']<=ddur+.0001:raise ValueError('Bad blend window')
    frame=min(dframes-1,round(c['donorTime']/ddur*(dframes-1)))
    pose=list(field(ds,'referencePose'))
    for i,bone in enumerate(di):pose[bone]=draw[frame*dtracks+i]
    # A sparse donor's absent fingers are not an authored open-hand pose.
    # Callers explicitly select absent bones whose source grip must survive.
    fallback=c.get('sourcePoseFallbackBones',[])
    anchor=min(frames-1,math.floor(start/duration*(frames-1)))
    for name in fallback:
        if name not in bone_names:raise ValueError('Unknown fallback bone '+name)
        bone=bone_names.index(name)
        if bone in di or bone not in indices:raise ValueError('Fallback requires absent donor and present source track '+name)
        pose[bone]=copy.deepcopy(raw[anchor*tracks+indices.index(bone)])
    motion_report=None
    if 'rootMotionStopTime' in c:
        stop=float(c['rootMotionStopTime'])
        if not start<stop<=end:raise ValueError('Root motion stop must fall inside blend window')
        motion=obj(root,types,'hkaDefaultAnimatedReferenceFrame')
        samples=field(motion,'referenceFrameSamples');md=float(field(motion,'duration').get('dec'))
        step=md/(len(samples)-1);at=math.floor(start/step)
        if at<1:raise ValueError('Root deceleration requires a preceding sample')
        p=[float(x.get('dec')) for x in samples[at]];prev=[float(x.get('dec')) for x in samples[at-1]]
        velocity=[(x-y)/step for x,y in zip(p,prev)];span=stop-at*step
        for n in range(at+1,len(samples)):
            u=min(1,(n*step-at*step)/span)
            # Integral of 1-smoothstep: continuous velocity at both boundaries,
            # followed by a constant root position instead of a moving idle.
            integral=span*(u-u*u*u+.5*u*u*u*u)
            for scalar,x,v in zip(samples[n],p,velocity):setreal(scalar,x+v*integral)
        motion_report=dict(startSample=at,startTime=at*step,stopTime=stop,sourceVelocity=velocity)
    retiming=None;source_raw=None
    if 'sourceTailEnd' in c:
        source_end=c['sourceTailEnd']
        if isinstance(source_end,bool) or not isinstance(source_end,(int,float)) or not math.isfinite(source_end):
            raise ValueError('sourceTailEnd must be a finite number')
        if not start<source_end<=end:
            raise ValueError('sourceTailEnd must be after blendStart and no later than blendEnd')
        source_raw=[copy.deepcopy(x) for x in raw]
        retiming=dict(sourceStart=start,sourceEnd=source_end,targetStart=start,targetEnd=end,
                      sourceSecondsPerOutputSecond=(source_end-start)/(end-start),
                      selectedTracks=len(selected_indices),activePrefixUnchanged=True)
    before=[ET.tostring(x) for x in raw];preserved=0;changed=0
    for f in range(frames):
        time=duration*f/(frames-1)
        if time<=start:preserved+=1;continue
        u=min(1,(time-start)/(end-start))
        t=u*u*(3-2*u) if curve=='smoothstep' else u*u*u*(10+u*(-15+6*u))
        if source_raw is not None:
            sampled=(start+u*(source_end-start))/duration*(frames-1)
            lo=min(frames-1,math.floor(sampled));hi=min(frames-1,lo+1);fraction=sampled-lo
        for track,bone in enumerate(indices):
            if bone not in selected_indices:continue
            rec=raw[f*tracks+track];dst=pose[bone]
            for name in ['translation','rotation','scale']:
                x,y=values(rec,name),values(dst,name)
                if source_raw is not None:
                    left=values(source_raw[lo*tracks+track],name);right=values(source_raw[hi*tracks+track],name)
                    x=slerp(left,right,fraction) if name=='rotation' else [v+(w-v)*fraction for v,w in zip(left,right)]
                z=slerp(x,y,t) if name=='rotation' else [u+(v-u)*t for u,v in zip(x,y)]
                if not all(math.isfinite(q) for q in z):raise ValueError('Nonfinite pose')
                for scalar,value in zip(field(rec,name),z):setreal(scalar,value)
            changed+=1
    assert all(ET.tostring(raw[i])==before[i] for i in range(preserved*tracks))
    assert all(ET.tostring(raw[f*tracks+t])==before[f*tracks+t] for f in range(frames) for t,bone in enumerate(indices) if bone not in selected_indices)
    # Keep the embedded skeleton only in diagnostic XML, not the game payload.
    work.mkdir(parents=True);preview=work/'with-skeleton.xml';ET.ElementTree(root).write(preview,encoding='utf-8',xml_declaration=True)
    container=obj(root,types,'hkaAnimationContainer');sk=field(container,'skeletons');attrs=dict(sk.attrib);sk.clear();sk.attrib.update(attrs);sk.set('count','0')
    planned=work/'planned.xml';ET.ElementTree(root).write(planned,encoding='utf-8',xml_declaration=True)
    def run(p):
        q=subprocess.run([c['hkLibCli'],str(p),'--registry='+c['registry']],capture_output=True,text=True)
        if q.returncode or 'Conversion failed' in q.stdout:raise RuntimeError(q.stdout+q.stderr)
    run(planned);binary=planned.with_suffix('.hkx');rb=work/'readback.hkx';rb.write_bytes(binary.read_bytes());run(rb)
    if hk.semantic(planned)!=hk.semantic(rb.with_suffix('.xml')):raise ValueError('Typed output differs')
    out.parent.mkdir(parents=True,exist_ok=True);out.write_bytes(binary.read_bytes())
    report=dict(status='PASS',input=c['input'],inputSha256=c['inputSha256'],donor=c['donor'],donorSha256=c['donorSha256'],output=str(out),outputSha256=sha(out),blendStart=start,blendEnd=end,blendCurve=curve,tailExtension=extension,sourceTailRetiming=retiming,frames=frames,tracks=tracks,unchangedPrefixFrames=preserved,changedTailTransforms=changed,typedReadbackExact=True,durationAndExtractedMotionUnchanged=motion_report is None and extension is None,rootMotionDeceleration=motion_report,sourcePoseFallbackBones=fallback,blendBones=selected,unselectedTracksUnchanged=True,gameplayVerified=False)
    pathlib.Path(c['report']).write_text(json.dumps(report,indent=2),encoding='utf8');print(json.dumps(report))
if __name__=='__main__':main()
