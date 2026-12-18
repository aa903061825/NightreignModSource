"""Read exact Unity material variants and preserve their original shader math.

This entry reuses ShaderAdapter's maintained blob/parameter/DXBC readers. It
does not modify Unity inputs or claim the exported math has a native bridge.
"""
from __future__ import annotations
import argparse, hashlib, json, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'EldenNR-ShaderAdapter'))
import os
if os.environ.get('UNITY_SHADER_TOOLS'):
    sys.path.insert(0, os.environ['UNITY_SHADER_TOOLS'])
from unity_params import merge
from unity_dxbc_hlsl import Translator, TranslationError

def load(p):
    return json.loads(Path(p).read_text(encoding='utf-8-sig'))

def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()

def save(p, data):
    p = Path(p)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(data, ensure_ascii=False, indent=2)+'\n', encoding='utf8')

def properties(fields):
    return {kind:{r['Key']:r['Value'] for r in values}
            for kind,values in fields['m_SavedProperties'].items()}

def run(inventory, source_root, output):
    inventory, source_root, output = map(lambda p:Path(p).resolve(), (inventory,source_root,output))
    if output.exists():
        raise FileExistsError('Choose a fresh variant output directory')
    identity = sha(inventory)
    data=load(inventory)
    shader_objects = {}
    for material in data['materials']:
        sid=str(material['fields']['m_Shader']['m_PathID'])
        matches=list((source_root/'resources'/'source_objects').glob('*/'+sid+'/object.json'))
        if len(matches)!=1:
            raise ValueError('Missing or ambiguous actual Shader object: '+sid)
        shader_objects[sid]=matches[0]
    profiles=[]; variants=[]; cache={}; failures=[]
    output.mkdir(parents=True)
    for m in data['materials']:
        f=m['fields']; sid=str(f['m_Shader']['m_PathID'])
        matpath=source_root/m['identity']['fields']
        if load(matpath)!=f:
            raise ValueError('Source inventory/material mismatch: '+f['m_Name'])
        keywords=f['m_ValidKeywords']; key=(sid,tuple(sorted(keywords)))
        if key not in cache:
            label=hashlib.sha256(repr(key).encode()).hexdigest()[:16]
            dest=output/'variants'/label
            from source_shader import inspect
            inspect(shader_objects[sid],dest,keywords)
            inspected=load(dest/'inspection.json'); rows=[]
            for program in inspected['programs']:
                base=dest/program['label']
                contract=merge(load(base.with_suffix('.interface.json')),base.with_suffix('.params.bin').read_bytes())
                save(base.with_suffix('.contract.json'),contract)
                row=dict(program,asm=str(base.with_suffix('.asm')),contract=str(base.with_suffix('.contract.json')))
                if '-fragment-' in program['label']:
                    try:
                        t=Translator(base.with_suffix('.asm').read_text('utf8'))
                        hlsl=t.standalone(t.translate())
                        base.with_suffix('.hlsl').write_text(hlsl,encoding='utf8')
                        row.update(mathTranslated=True,sourceInstructions=len(t.trace),inputs=t.inputs,buffers=t.buffers,textures=t.textures,samplers=t.samplers)
                        save(base.with_suffix('.trace.json'),dict(sourceSha256=sha(base.with_suffix('.asm')),trace=t.trace))
                    except TranslationError as ex:
                        row.update(mathTranslated=False,reason=str(ex))
                        failures.append(dict(variant=label,program=program['label'],reason=str(ex)))
                rows.append(row)
            cache[key]=dict(key=label,source=dict(path=str(shader_objects[sid]),sha256=sha(shader_objects[sid])),programs=rows)
            variants.append(cache[key])
        profile=dict(identity=m['identity'],source=dict(path=str(matpath),sha256=sha(matpath)),variant=cache[key]['key'],keywords=keywords,properties=properties(f),renderQueue=f['m_CustomRenderQueue'],disabledShaderPasses=f['disabledShaderPasses'],originalFields=f)
        profile_path=output/'profiles'/(f['m_Name']+'.json')
        save(profile_path,profile)
        if load(profile_path)['originalFields']!=load(matpath):
            raise ValueError('Material roundtrip changed source values')
        profiles.append(dict(name=f['m_Name'],path=str(profile_path),sha256=sha(profile_path),variant=profile['variant']))
    if sha(inventory)!=identity:
        raise ValueError('Source inventory changed during extraction')
    result=dict(schema='EldenNR.UnityVfx.SourceMaterials.v1',inventory=dict(path=str(inventory),sha256=identity),sourceRoot=str(source_root),materials=profiles,variants=variants,failures=failures,sourceMathPreserved=not failures,nativeBridge=False,gameplayAccepted=False)
    save(output/'materials.json',result)
    print(json.dumps(dict(materials=len(profiles),variants=len(variants),failures=failures),ensure_ascii=False))
    return result

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--inventory',required=True)
    parser.add_argument('--source-root',required=True)
    parser.add_argument('--output',required=True)
    a=parser.parse_args()
    run(a.inventory,a.source_root,a.output)
