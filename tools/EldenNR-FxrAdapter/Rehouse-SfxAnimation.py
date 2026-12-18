"""Standalone NR SFX skeleton/animation from hash-locked HKLib XML.
Only skeleton identity and the explicit extracted-motion reference may change.
"""
import argparse, hashlib, importlib.util, json, pathlib, subprocess, xml.etree.ElementTree as ET

def sha(p):return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--config',required=True);a=ap.parse_args()
    c=json.loads(pathlib.Path(a.config).read_text(encoding='utf-8-sig'))
    helper=pathlib.Path(__file__).resolve().parent.parent/'HavokAnimationMirror/Bake-AnimationMirror.py'
    spec=importlib.util.spec_from_file_location('havok_semantic',helper);h=importlib.util.module_from_spec(spec);spec.loader.exec_module(h)
    if sha(c['registry'])!=c['registrySha256']:raise ValueError('Stale target registry')
    work=pathlib.Path(c['work']);work.mkdir(parents=True,exist_ok=True)
    ledger=[]
    for entry in c['files']:
        src=pathlib.Path(entry['sourceXml']);out=pathlib.Path(entry['output'])
        if sha(src)!=entry['sourceSha256'] or out.exists():raise ValueError('Stale input or occupied output')
        root,types,objects=h.load_xml(src);changes=[]
        for obj in objects.values():
            kind=types[obj.get('typeid')];record=obj.find('record')
            field='name' if kind=='hkaSkeleton' else 'originalSkeletonName' if kind=='hkaAnimationBinding' else None
            if field:
                string=h.field(record,field)
                if string.get('value')!=c['sourceName']:raise ValueError('Unexpected skeleton identity')
                string.set('value',c['targetName']);changes.append(kind+'.'+field)
            if entry.get('stripExtractedMotion') and kind in ('hkaSplineCompressedAnimation','hkaInterleavedUncompressedAnimation'):
                h.field(record,'extractedMotion').set('id','object0');changes.append(kind+'.extractedMotion')
        if not changes:raise ValueError('No identity consumer found')
        planned=work/(out.stem+'.xml');ET.ElementTree(root).write(planned,encoding='utf-8',xml_declaration=True)
        def run(p):
            r=subprocess.run([c['hkLibCli'],str(p),'--registry='+c['registry']],capture_output=True,text=True,timeout=45)
            if r.returncode:raise RuntimeError(r.stdout+r.stderr)
        run(planned);binary=planned.with_suffix('.hkx')
        rd=work/(out.stem+'-readback');rd.mkdir(exist_ok=True);rb=rd/binary.name;rb.write_bytes(binary.read_bytes());run(rb)
        if h.semantic(planned)!=h.semantic(rb.with_suffix('.xml')):raise ValueError('Complete reachable typed readback mismatch')
        out.parent.mkdir(parents=True,exist_ok=True);out.write_bytes(binary.read_bytes())
        ledger.append({'input':str(src),'inputSha256':sha(src),'output':str(out),'outputSha256':sha(out),'changes':changes,'standaloneReadWithoutCompendium':True,'typedReadbackEqual':True})
    report={'status':'PASS','files':ledger,'gameplayVerified':False}
    pathlib.Path(c['report']).write_text(json.dumps(report,indent=2),encoding='utf8');print(json.dumps(report))
if __name__=='__main__':main()
