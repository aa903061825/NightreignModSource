"""Hash-locked Havok 2018 SDK mirror bake with NR serialization/readback.
The pinned engine is extracted from the project-provided AnimationMirrorHavok
archive. This wrapper never launches its GUI and never changes a game skeleton.
"""
from __future__ import annotations
import argparse, hashlib, json, subprocess, xml.etree.ElementTree as ET
from pathlib import Path
ENGINE_SHA256='687c3076703e4b66222327560d1b925743b0fd074f6896291c036988c43b4a9c'

def digest(path: Path) -> str:
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def load_xml(path: Path):
    root=ET.parse(path).getroot()
    types={t.get('id'):t.find('name').get('value') for t in root.findall('type')}
    objects={o.get('id'):o for o in root.findall('object')}
    return root,types,objects
def semantic(path: Path):
    root,types,objects=load_xml(path)
    def node(e):
        if e.tag=='pointer':
            ref=e.get('id')
            return None if ref=='object0' else obj(objects[ref])
        if e.tag=='integer':return ('integer',int(e.get('value')))
        if e.tag=='real':return ('real',int(e.get('hex')[1:],16))
        if e.tag=='string':return ('string',e.get('value',''))
        if e.tag=='bool':return ('bool',e.get('value'))
        return (e.tag,e.get('name'),tuple(node(x) for x in e))
    def obj(e):return (types[e.get('typeid')],node(e.find('record')))
    return obj(root.find('object'))
def objects_of(path: Path,name: str):
    _,types,objects=load_xml(path)
    return [o for o in objects.values() if types[o.get('typeid')]==name]
def field(record,name):
    result=record.find(f"field[@name='{name}']")
    if result is None or len(result)!=1:raise ValueError('Missing typed field '+name)
    return result[0]
def save_json(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(value,ensure_ascii=False,indent=2),encoding='utf-8')
def run(command,log):
    result=subprocess.run([str(x) for x in command],capture_output=True,text=True,encoding='utf-8',errors='replace')
    log.write_text(result.stdout+result.stderr,encoding='utf-8')
    if result.returncode:raise RuntimeError(str(command[0])+' failed: '+result.stderr[-2000:]+result.stdout[-2000:])
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--request',required=True);args=ap.parse_args()
    request=Path(args.request).resolve();r=json.loads(request.read_text(encoding='utf-8-sig'))
    if r.get('schema')!='EldenNR.HavokMirrorBake.v1':raise ValueError('Unsupported request')
    engine=Path(__file__).resolve().parent/'AnimationMirrorEngine.exe'
    if digest(engine)!=ENGINE_SHA256:raise ValueError('Pinned mirror engine identity differs')
    paths={k:Path(r[k]).resolve() for k in ('input','skeleton','hkLibCli','sourceRegistry','targetRegistry','output','report','work')}
    for key in ('input','skeleton','sourceRegistry','targetRegistry'):
        if digest(paths[key])!=r[key+'Sha256']:raise ValueError('Hash preimage differs: '+key)
    output=paths['output'];work=paths['work'];work.mkdir(parents=True,exist_ok=True)
    if output.exists() or output in [paths['input'],paths['skeleton']]:raise ValueError('Existing or overlapping output is protected')
    axis=r.get('axis');
    if axis not in ('x','y','z'):raise ValueError('Explicit x/y/z axis required')
    mirror=work/'sdk-mirror.hkx';source_xml=mirror.with_suffix('.xml')
    if mirror.exists():raise ValueError('Fresh work directory required')
    command=[engine,'--skeleton',paths['skeleton'],'--axis',axis,'--sdk-mirror','--invariants','reference','--pc64']
    if r.get('compendium'):
        comp=Path(r['compendium']).resolve()
        if digest(comp)!=r['compendiumSha256']:raise ValueError('Compendium preimage differs')
        command.extend(['--compendium',comp])
    command.extend([paths['input'],mirror]);run(command,work/'mirror.log')
    run([paths['hkLibCli'],mirror,'--registry='+str(paths['sourceRegistry'])],work/'decode-source.log')
    root,types,objects=load_xml(source_xml)
    containers=[o for o in objects.values() if types[o.get('typeid')]=='hkaAnimationContainer']
    if len(containers)!=1:raise ValueError('Ambiguous animation container')
    # The engine embeds its source rig for interchange. The game owns the rig;
    # remove only that container reference before encoding the animation payload.
    skeletons=field(containers[0].find('record'),'skeletons');attributes=dict(skeletons.attrib);skeletons.clear();skeletons.attrib.update(attributes);skeletons.set('count','0')
    encode=work/'nr-payload.xml';ET.ElementTree(root).write(encode,encoding='utf-8',xml_declaration=True)
    run([paths['hkLibCli'],encode,'--registry='+str(paths['targetRegistry'])],work/'encode-nr.log')
    encoded=encode.with_suffix('.hkx');readback_dir=work/'readback';readback_dir.mkdir()
    readback=readback_dir/'nr-payload.hkx';readback.write_bytes(encoded.read_bytes())
    run([paths['hkLibCli'],readback,'--registry='+str(paths['targetRegistry'])],work/'decode-nr.log')
    actual=readback.with_suffix('.xml')
    if semantic(encode)!=semantic(actual):raise ValueError('Complete reachable typed-value readback differs')
    animations=objects_of(actual,'hkaInterleavedUncompressedAnimation');bindings=objects_of(actual,'hkaAnimationBinding')
    if len(animations)!=1 or len(bindings)!=1:raise ValueError('Expected one animation and binding')
    a=animations[0].find('record');b=bindings[0].find('record');tracks=int(field(a,'numberOfTransformTracks').get('value'))
    count=int(field(a,'transforms').get('count'));indices=[int(x.get('value')) for x in field(b,'transformTrackToBoneIndices')]
    if tracks<=0 or count%tracks or len(indices)!=tracks or len(set(indices))!=tracks or min(indices)<0:raise ValueError('Invalid baked track binding')
    output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(encoded.read_bytes())
    result={'schema':'EldenNR.HavokMirrorBakeReport.v1','status':'PASS','input':str(paths['input']),'inputSha256':r['inputSha256'],'skeletonSha256':r['skeletonSha256'],'engineSha256':ENGINE_SHA256,'toolSha256':digest(Path(__file__)),'output':str(output),'outputSha256':digest(output),'mirrorMode':'SDK_REFERENCE_POSE_INVARIANTS','axis':axis,'transformTracks':tracks,'frames':count//tracks,'duration':field(a,'duration').get('dec'),'completeReachableTypedValueReadback':True,'embeddedSkeletonRemoved':True,'runtimeMirrorFlagRequired':False,'gameplayVerified':False}
    save_json(paths['report'],result);print(json.dumps(result))
if __name__=='__main__':main()
