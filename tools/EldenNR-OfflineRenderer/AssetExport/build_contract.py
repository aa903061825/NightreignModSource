"""Join actual exported FLVER/MATBIN/TPF with hash-pinned adapter recipe; read DXIL reflection."""
import argparse, hashlib, json, pathlib, re, subprocess
p=argparse.ArgumentParser();p.add_argument('--assets',required=True);p.add_argument('--adapter-recipe',required=True);p.add_argument('--dxc',required=True);p.add_argument('--helper-recipes',nargs='*',default=[]);a=p.parse_args()
root=pathlib.Path(a.assets);asset=json.loads((root/'asset.json').read_text(encoding='utf-8-sig'));recipe=json.loads(pathlib.Path(a.adapter_recipe).read_text(encoding='utf-8-sig'))
def pinned(pin):
    path=pathlib.Path(pin['path']);data=path.read_bytes();assert hashlib.sha256(data).hexdigest()==pin['sha256'],path
    return json.loads(data)
profiles={x['modelMaterial']:x for x in recipe['profiles']};textures={x['name']:x for x in asset['textures']};out=[]
helperRecipes=[json.loads(pathlib.Path(x).read_text(encoding='utf-8-sig')) for x in a.helper_recipes]
editable={}
for hr in helperRecipes:
    for selected in hr['materials']:editable.setdefault(selected['name'],(hr,selected))
generatorFiles=[]
if editable:
    toolRoot=pathlib.Path(__file__).resolve().parents[2];gen=root/'generator';gen.mkdir(exist_ok=True)
    for source in [toolRoot/'EldenNR-ShaderAdapter'/'unity_native_hlsl.py',toolRoot/'EldenNR-ShaderAdapter'/'unity_dxbc_hlsl.py']:
        data=source.read_bytes();(gen/source.name).write_bytes(data);generatorFiles.append(dict(file='generator/'+source.name,sha256=hashlib.sha256(data).hexdigest()))
for mesh in asset['meshes']:
    mat=asset['materials'][mesh['materialIndex']];prof=profiles.get(mat['name']);prefix=prof['privateFamily'] if prof else 'XY08Native3Glow';audit=pinned(prof['audit']) if prof else None
    sourceProfile=pinned(prof['profile']) if prof else None;localProfile=None;localHelper=None
    if prof:
        (root/'source-materials').mkdir(exist_ok=True);(root/'helpers').mkdir(exist_ok=True)
        localProfile='source-materials/'+prefix+'.json';(root/localProfile).write_text(json.dumps(sourceProfile,ensure_ascii=False,indent=2),encoding='utf-8')
        helperData=pathlib.Path(prof['helper']['path']).read_bytes();assert hashlib.sha256(helperData).hexdigest()==prof['helper']['sha256']
        localHelper='helpers/'+prefix+'.dxil';(root/localHelper).write_bytes(helperData)
    bindings=[]
    for t in mat['textures']:
        name=pathlib.PurePosixPath(t['path'].replace('\\','/')).stem;tex=textures.get(name)
        auditBind=next((b for b in audit['textureBindings'] if b['nativeName']==t['paramName']),None) if audit else None
        bindings.append(dict(paramName=t['paramName'],textureName=name,textureFile=tex['file'] if tex else None,nativeSlot=auditBind['nativeSlot'] if auditBind else None,sourceIndex=auditBind['index'] if auditBind else None,sourceProperty=auditBind['name'] if auditBind else None,colorSpace=prof['textureColorSpaces'].get(auditBind['name']) if auditBind else None,tilingScale=t['tilingScale'],tilingTypeU=t['tilingTypeU'],tilingTypeV=t['tilingTypeV']))
    programs=[]
    for suffix in ['Gbuf','Fwd']:
        file=root/'shaders'/prefix/(prefix+'_'+suffix+'.ppo')
        if not file.exists():continue
        result=subprocess.run([a.dxc,'-dumpbin',str(file)],capture_output=True,text=True);assert result.returncode==0,(file,result.stderr)
        dump=file.with_suffix('.reflection.txt');dump.write_text(result.stdout,encoding='utf-8')
        section=result.stdout.split('; Resource Bindings:')[-1].split('; ViewId state:')[0];rb=[]
        for line in section.splitlines():
            m=re.match(r';\s*(\S+)\s+(cbuffer|texture|sampler|UAV|StructuredBuffer)\s+.*?\s+((?:cb|t|s|u)\d+)\s+(\d+)\s*$',line)
            if m:rb.append(dict(name=m[1],kind=m[2],bind=m[3],count=int(m[4])))
        cb=[];current=None
        for line in result.stdout.splitlines():
            start=re.fullmatch(r'; cbuffer\s+(\w+)\s*',line)
            if start:current={'name':start[1],'fields':[]};cb.append(current);continue
            if line=='; }' or line.startswith('; Resource Bindings:'):current=None
            field=re.match(r';\s+(?:(column_major|row_major)\s+)?((?:float|uint|int|bool)(?:\d(?:x\d)?)?)\s+(\w+)(?:\[(\d+)\])?;\s*; Offset:\s*(\d+)',line)
            if current and field:current['fields'].append(dict(major=field[1],type=field[2],name=field[3],count=int(field[4] or 1),offset=int(field[5])))
            size=re.search(r';\s*}\s+(\w+);\s*; Offset:\s*0 Size:\s*(\d+)',line)
            if current and size and size[1]==current['name']:current['size']=int(size[2])
        programs.append(dict(passName=suffix,file=str(file.relative_to(root)).replace('\\','/'),sha256=hashlib.sha256(file.read_bytes()).hexdigest(),reflection=str(dump.relative_to(root)).replace('\\','/'),resourceBindings=rb,constantBuffers=cb))
    # Native sampler ID comes from the reflected texture identifier, not list order.
    for b in bindings:
        if b['nativeSlot'] is not None:continue
        ident=re.search(r'Texture2D_(\d+)',b['paramName'])
        if not ident:continue
        hits={int(x['bind'][1:]) for program in programs for x in program['resourceBindings'] if x['kind']=='texture' and re.search(r'Texture2D_'+ident[1]+r'$',x['name'])}
        if len(hits)==1:b['nativeSlot']=next(iter(hits));b['mappingEvidence']='Native texture identifier matched actual DXIL reflection'
    rebuild=None
    if audit and audit['material'] in editable:
        hr,selected=editable[audit['material']];local=root/'rebuild'/prefix;local.mkdir(parents=True,exist_ok=True);inputs={}
        for key,pin in dict(asm=selected['source']['asm'],contract=selected['source']['contract'],textures=hr['textures'],scene=hr['scene']).items():
            data=pathlib.Path(pin['path']).read_bytes();assert hashlib.sha256(data).hexdigest()==pin['sha256']
            name=key+('.asm' if key=='asm' else '.json');(local/name).write_bytes(data);inputs[key]=dict(file=str((local/name).relative_to(root)).replace('\\','/'),sha256=pin['sha256'])
        rebuild=dict(inputs=inputs,controls={k:selected[k] for k in ['hosieryLayer','authoredColorScale','faceLightingNormal','portraitFill','furHarmony'] if k in selected},generatorFiles=generatorFiles)
    out.append(dict(meshIndex=mesh['meshIndex'],nativeMaterial=mat['name'],sourceMaterial=audit['material'] if audit else None,family=prefix,profile=prof,sourceProfileFile=localProfile,helperFile=localHelper,audit=audit,bindings=bindings,programs=programs,rebuild=rebuild))
contract=dict(schema='EldenNR.OfflineMaterialContract.v1',adapterRecipe=str(pathlib.Path(a.adapter_recipe).resolve()),materials=out,boundary='Exact v20 asset bytes and static bindings. Runtime scene/instance/skinning/environment buffers require production rules or directed capture. No GPU or game execution.',gBufferOutputPolicy=recipe.get('gBufferOutputPolicy'),sourceShadedWeight=recipe.get('sourceShadedWeight'),gBufferMaterialResponse=recipe.get('gBufferMaterialResponse'))
(root/'material-contract.json').write_text(json.dumps(contract,ensure_ascii=False,indent=2),encoding='utf-8');print('CONTRACT',len(out),'materials')
