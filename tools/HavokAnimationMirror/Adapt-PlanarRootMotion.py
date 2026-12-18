"""Transfer declared planar reference-frame channels between hash-pinned HKLib XML clips.
Bone animation, binding, vertical displacement and yaw remain source-owned.
Requires an explicit, monotone phase map; does not infer a game's aim semantics.
"""
from __future__ import annotations
import argparse,copy,hashlib,importlib.util,json,math,struct,subprocess,xml.etree.ElementTree as ET
from pathlib import Path
spec=importlib.util.spec_from_file_location('havok_semantics',Path(__file__).with_name('Bake-AnimationMirror.py'));sem=importlib.util.module_from_spec(spec);spec.loader.exec_module(sem)
def number(e: ET.Element) -> float:
    if e.tag!='real':raise ValueError('Expected real')
    return struct.unpack('>d',int(e.attrib['hex'][1:],16).to_bytes(8,'big'))[0]
def real(e: ET.Element,value: float) -> None:
    value=struct.unpack('<f',struct.pack('<f',value))[0]
    if not math.isfinite(value):raise ValueError('Nonfinite motion')
    e.set('dec',format(value,'.9g'));e.set('hex','#'+struct.pack('>d',value).hex())
def reference(root: ET.Element):
    types={t.get('id'):t.find('name').get('value') for t in root.findall('type')}
    hits=[o for o in root.findall('object') if types[o.get('typeid')]=='hkaDefaultAnimatedReferenceFrame']
    if len(hits)!=1:raise ValueError('One default reference frame required')
    record=hits[0].find('record');fields={f.get('name'):f for f in record.findall('field')}
    duration=number(fields['duration'][0]);array=fields['referenceFrameSamples'][0]
    samples=[list(a) for a in array]
    if duration<=0 or len(samples)<2 or any(len(a)!=4 for a in samples):raise ValueError('Invalid reference samples')
    if int(array.get('count'))!=len(samples):raise ValueError('Sample count mismatch')
    if any(not math.isfinite(number(e)) for a in samples for e in a):raise ValueError('Nonfinite source samples')
    basis={k:[number(e) for e in fields[k][0]] for k in ['up','forward']}
    return duration,samples,basis

def interpolate(t: float,points: list[list[float]]) -> float:
    if t<=points[0][0]:return points[0][1]
    for (x0,y0),(x1,y1) in zip(points,points[1:]):
        if t<=x1:return y0+(y1-y0)*(t-x0)/(x1-x0)
    return points[-1][1]
def execute(request: Path) -> dict:
    q=json.loads(request.read_text('utf-8-sig'))
    if q.get('schema')!='EldenNR.PlanarRootMotionAdapter.v1':raise ValueError('Schema mismatch')
    paths={k:Path(q[k]).resolve() for k in ['inputXml','donorXml','registry','hkLibCli','output','work','report']}
    for k in ['inputXml','donorXml','registry','hkLibCli']:
        if sem.digest(paths[k])!=q[k+'Sha256']:raise ValueError('Stale '+k)
    if paths['output'].exists() or paths['report'].exists():raise ValueError('Existing output/report is protected')
    if paths['output'] in [paths['inputXml'],paths['donorXml']]:raise ValueError('Input is protected')
    axes=q.get('axes');knots=q.get('timeMap')
    if not isinstance(axes,list) or not axes or len(set(axes))!=len(axes) or any(type(a)!=int or a not in [0,2] for a in axes):raise ValueError('Only explicit unique planar channels 0/2 are allowed')
    source=ET.parse(paths['inputXml']).getroot();donor=ET.parse(paths['donorXml']).getroot()
    duration,samples,basis=reference(source);dd,ds,db=reference(donor)
    if basis!=db:raise ValueError('Reference coordinate bases differ')
    if not isinstance(knots,list) or len(knots)<2 or any(len(p)!=2 or any(type(n) not in [int,float] or not math.isfinite(n) for n in p) for p in knots):raise ValueError('Explicit finite phase knots required')
    if abs(knots[0][0])>1e-7 or abs(knots[0][1])>1e-7 or abs(knots[-1][0]-duration)>1e-4 or abs(knots[-1][1]-dd)>1e-4:raise ValueError('Phase map must cover both complete durations')
    if any(b[0]<=a[0] or b[1]<=a[1] for a,b in zip(knots,knots[1:])):raise ValueError('Phase map must be strictly monotone')
    original=[[copy.deepcopy(e) for e in a] for a in samples]
    donor_points={axis:[[j*dd/(len(ds)-1),number(a[axis])] for j,a in enumerate(ds)] for axis in axes}
    for j,a in enumerate(samples):
        t=j*duration/(len(samples)-1);mapped=interpolate(t,knots)
        for axis in axes:real(a[axis],number(original[0][axis])+interpolate(mapped,donor_points[axis])-number(ds[0][axis]))
    work=paths['work'];work.mkdir(parents=True,exist_ok=True);planned=work/'planned.xml'
    if planned.exists():raise ValueError('Fresh operation work required')
    ET.ElementTree(source).write(planned,encoding='utf-8',xml_declaration=True)
    sem.run([paths['hkLibCli'],planned,'--registry='+str(paths['registry'])],work/'encode.log')
    encoded=planned.with_suffix('.hkx')
    if not encoded.is_file():raise ValueError('HKLib did not encode')
    rb=work/'readback';rb.mkdir();binary=rb/'motion.hkx';binary.write_bytes(encoded.read_bytes())
    sem.run([paths['hkLibCli'],binary,'--registry='+str(paths['registry'])],work/'readback.log');actual=binary.with_suffix('.xml')
    if not actual.is_file() or sem.semantic(planned)!=sem.semantic(actual):raise ValueError('Complete typed roundtrip differs')
    reverse=ET.parse(actual).getroot();rd,rs,rbase=reference(reverse)
    if len(rs)!=len(original) or rd!=duration or rbase!=basis:raise ValueError('Motion identity changed')
    for j,a in enumerate(rs):
        for axis in axes:a[axis].attrib.clear();a[axis].attrib.update(original[j][axis].attrib)
    inv=work/'inverse.xml';ET.ElementTree(reverse).write(inv,encoding='utf-8',xml_declaration=True)
    if sem.semantic(inv)!=sem.semantic(paths['inputXml']):raise ValueError('Non-owned bone/vertical/yaw/binding data changed')
    for k in ['inputXml','donorXml','registry','hkLibCli']:
        if sem.digest(paths[k])!=q[k+'Sha256']:raise ValueError('Input changed during operation')
    paths['output'].parent.mkdir(parents=True,exist_ok=True);paths['output'].write_bytes(encoded.read_bytes())
    report={'status':'PASS','schema':'EldenNR.PlanarRootMotionAdapterReport.v1','request':str(request),'requestSha256':sem.digest(request),'inputXmlSha256':q['inputXmlSha256'],'donorXmlSha256':q['donorXmlSha256'],'output':str(paths['output']),'outputSha256':sem.digest(paths['output']),'axes':axes,'timeMap':knots,'duration':duration,'sampleCount':len(samples),'completeTypedReadback':True,'inverseSourceSemanticsEqual':True,'poseVerticalYawBindingPreserved':True,'gameplayVerified':False}
    sem.save_json(paths['report'],report);return report
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--request',required=True);args=p.parse_args();r=execute(Path(args.request).resolve());print(json.dumps(r))
