"""Bake one explicit sampled pose into a private, stationary NR animation.

Requires inspected interleaved HKLib XML, not arbitrary compressed input.
The caller owns the selected pose, duration, route and gameplay events.
"""
import argparse, copy, importlib.util, json, math, pathlib
import xml.etree.ElementTree as ET

HERE=pathlib.Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('hk',HERE/'Bake-AnimationMirror.py')
hk=importlib.util.module_from_spec(spec);spec.loader.exec_module(hk)

def record(root,types,name):
    rows=[o.find('record') for o in root.findall('object') if types[o.get('typeid')]==name]
    if len(rows)!=1:raise ValueError('Expected exactly one '+name)
    return rows[0]

def real(element,value):
    import struct
    value=struct.unpack('<f',struct.pack('<f',value))[0]
    element.set('dec',format(value,'.17g'));element.set('hex','#'+struct.pack('>d',value).hex())

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--request',required=True);args=ap.parse_args()
    c=json.loads(pathlib.Path(args.request).read_text(encoding='utf-8-sig'))
    if c.get('schema')!='EldenNR.AnimationHold.v1':raise ValueError('Unsupported schema')
    paths={k:pathlib.Path(c[k]).resolve() for k in ('inputXml','registry','hkLibCli','output','work','report')}
    for k in ('inputXml','registry','hkLibCli'):
        if hk.digest(paths[k])!=c[k+'Sha256']:raise ValueError('Stale '+k)
    if paths['output'].exists() or paths['work'].exists():raise ValueError('Fresh output/work required')
    root,types,_=hk.load_xml(paths['inputXml'])
    a=record(root,types,'hkaInterleavedUncompressedAnimation')
    b=record(root,types,'hkaAnimationBinding')
    tracks=int(hk.field(a,'numberOfTransformTracks').get('value'))
    data=hk.field(a,'transforms');count=len(data);duration=float(hk.field(a,'duration').get('dec'))
    frames=count//tracks if tracks else 0
    indices=[int(x.get('value')) for x in hk.field(b,'transformTrackToBoneIndices')]
    if tracks<=0 or count%tracks or frames<2 or len(indices)!=tracks or len(set(indices))!=tracks or min(indices)<0:raise ValueError('Invalid sampled bindings')
    sample=float(c['sampleTime']);hold=float(c['duration']);rate=int(c['sampleRate'])
    if not all(math.isfinite(x) for x in (duration,sample,hold)) or not 0<=sample<=duration or not 0.1<=hold<=30 or not 1<=rate<=120:raise ValueError('Invalid hold timing')
    sourceFrame=round(sample/duration*(frames-1));pose=[copy.deepcopy(x) for x in data[sourceFrame*tracks:(sourceFrame+1)*tracks]]
    for transform in pose:
        for scalar in transform.iter('real'):
            if not math.isfinite(float(scalar.get('dec'))):raise ValueError('Nonfinite pose')
    outputFrames=round(hold*rate)+1
    data.clear();data.set('count',str(outputFrames*tracks))
    for _ in range(outputFrames):
        for transform in pose:data.append(copy.deepcopy(transform))
    floats=hk.field(a,'floats');floatTracks=int(hk.field(a,'numberOfFloatTracks').get('value'))
    if len(floats)!=frames*floatTracks:raise ValueError('Invalid float sample layout')
    fp=[copy.deepcopy(x) for x in floats[sourceFrame*floatTracks:(sourceFrame+1)*floatTracks]]
    floats.clear();floats.set('count',str(outputFrames*floatTracks))
    for _ in range(outputFrames):
        for value in fp:floats.append(copy.deepcopy(value))
    real(hk.field(a,'duration'),hold)
    # This private clip contains no motion or inherited annotation triggers.
    hk.field(a,'extractedMotion').set('id','object0')
    for annotation in hk.field(a,'annotationTracks'):
        events=hk.field(annotation,'annotations');events.clear();events.set('count','0')
    paths['work'].mkdir(parents=True)
    diagnostic=paths['work']/'with-skeleton.xml';ET.ElementTree(root).write(diagnostic,encoding='utf-8',xml_declaration=True)
    skeletons=hk.field(record(root,types,'hkaAnimationContainer'),'skeletons');skeletons.clear();skeletons.set('count','0')
    planned=paths['work']/'planned.xml';ET.ElementTree(root).write(planned,encoding='utf-8',xml_declaration=True)
    hk.run([paths['hkLibCli'],planned,'--registry='+str(paths['registry'])],paths['work']/'encode.log')
    binary=planned.with_suffix('.hkx');rb=paths['work']/'readback.hkx';rb.write_bytes(binary.read_bytes())
    hk.run([paths['hkLibCli'],rb,'--registry='+str(paths['registry'])],paths['work']/'decode.log')
    if hk.semantic(planned)!=hk.semantic(rb.with_suffix('.xml')):raise ValueError('Complete typed readback differs')
    ar,at,_=hk.load_xml(rb.with_suffix('.xml'));actual=hk.field(record(ar,at,'hkaInterleavedUncompressedAnimation'),'transforms')
    # Object/type numbering can change on encode; compare complete transform records.
    def values(x):return tuple((e.tag,e.get('name'),e.get('hex'),e.get('value')) for e in x.iter())
    ep=[values(x) for x in pose]
    if any([values(x) for x in actual[f*tracks:(f+1)*tracks]]!=ep for f in range(outputFrames)):raise ValueError('Pose is not constant after reopen')
    for k in ('inputXml','registry','hkLibCli'):
        if hk.digest(paths[k])!=c[k+'Sha256']:raise ValueError('Input changed during bake')
    paths['output'].parent.mkdir(parents=True,exist_ok=True);paths['output'].write_bytes(binary.read_bytes())
    hk.save_json(paths['report'],dict(status='PASS',inputXml=str(paths['inputXml']),inputXmlSha256=c['inputXmlSha256'],sourceFrame=sourceFrame,sourceTime=duration*sourceFrame/(frames-1),duration=hold,frames=outputFrames,tracks=tracks,output=str(paths['output']),outputSha256=hk.digest(paths['output']),allFramesEqualSourcePose=True,extractedMotionRemoved=True,typedReadbackExact=True,gameplayVerified=False))
    print('ANIMATION_HOLD_PASS',tracks,outputFrames)

if __name__=='__main__':main()
