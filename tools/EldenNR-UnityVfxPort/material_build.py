"""Build native SFX source helpers and complete private shader family plans."""
from __future__ import annotations
import argparse, copy, hashlib, json, re, subprocess, sys
from pathlib import Path
BASE=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(BASE/'EldenNR-ShaderAdapter'))
from build_unity_native import executable,canonical,sig_rows,metadata_tree
from build_burn_ir import Module,chunks
from unity_smd import append_textures
from material_math import source_math
from material_native_dxil import source_transport,source_rgba
from material_vertex import stretch_hlsl,append_vertex

def load(p):return json.loads(Path(p).read_text('utf-8-sig'))
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def save(p,x):p=Path(p);p.parent.mkdir(parents=True,exist_ok=True);p.write_text(json.dumps(x,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
def pin(p):return dict(path=str(Path(p).resolve()),sha256=sha(p))
def check(p):
    if sha(p['path'])!=p['sha256']:raise ValueError('Stale material bridge input '+p['path'])
    return Path(p['path'])

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!='EldenNR.UnityVfx.NativeMaterials.v1':raise ValueError('Unknown material build recipe')
    out=Path(r['output']).resolve()
    if out.exists():raise FileExistsError('Fresh shader build output required')
    inventory=load(check(r['inventory']));sources=load(check(r['sourceMaterials']));dds=load(check(r['textures']));native=load(check(r['nativeContracts']));ref=check(r['linearMetadataReference']).read_bytes()
    dxc=check(r['dxc']);family='S[A]_Soft_NoLight';carrier=next(b for b in native['bundles'] if b['family']==family)
    frame_path=check(r['nativeFrameReference']);frame_reference,_=executable(frame_path,dxc)
    carrier_pixel=next(x for x in carrier['members'] if x['name']==family+'_Fwd.ppo')
    if chunks(frame_path)['RTS0']!=chunks(carrier_pixel['path'])['RTS0']:raise ValueError('Frame/sampler provider root is different')
    reuse={}
    if 'reusePlan' in r:
        previous=load(check(r['reusePlan']));previous_proof=load(check(r['reuseProof']));previous_recipe=load(check(previous['recipe']))
        if previous_proof['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING' or previous_recipe['dxc']!=r['dxc'] or previous_recipe['sdk']!=r['sdk']:raise ValueError('Reusable SDK proof dependencies differ')
        for item in previous['compile']:
            verified=next(v for v in previous_proof['programs'] if v['output']==item['output'])
            if sha(item['ir'])!=item['irSha256'] or sha(item['output'])!=verified['sha256']:raise ValueError('Reusable native shader evidence changed')
            reuse[item['operation'],item['source']['sha256'],item['irSha256']]=(item,verified)
    actual_names={m['name'] for m in carrier['members']}
    required={family+'.metaparam',family+'_Fwd.vpo',family+'_Fwd.ppo',family+'_Fwd_[A].ppo'}
    if not required.issubset(actual_names) or len(actual_names)!=len(carrier['members']):raise ValueError('Pinned complete native Soft_NoLight SFX family required')
    materials={(m['identity']['cab'],m['identity']['id']):m for m in inventory['materials']}
    textures={(t['cab'],t['id']):t for t in dds['textures']};defaults={x['default']:x for x in dds['defaults']}
    source_profiles={p['name']:load(check(p)) for p in sources['materials']}
    variants={v['key']:v for v in sources['variants']};profiles=[];contexts={};psmap=[];compile=[];cache={};out.mkdir(parents=True)
    for p in inventory['particles']:
        if not p['materials'][0]:continue
        material=materials[(p['materials'][0]['cab'],p['materials'][0]['id'])];profile=source_profiles[material['identity']['name']]
        context=dict(material=material['identity'],startColor=p['settings']['InitialModule']['startColor'],ColorModule=p['settings']['ColorModule'],CustomDataModule=p['settings']['CustomDataModule'],UVModule=p['settings']['UVModule'])
        key=hashlib.sha256(json.dumps(context,sort_keys=True,separators=(',',':')).encode()).hexdigest()[:12]
        if key not in contexts:
            private=r['privatePrefix']+'_'+key
            variant=variants[profile['variant']];program=next(x for x in variant['programs'] if '-fragment-' in x['label'] and x['passState']['m_Name']=='ForwardLit')
            if not program['mathTranslated']:raise ValueError('Actual source ForwardLit math unavailable')
            asm=Path(program['asm']).read_text('utf8');contract=load(program['contract']);info={}
            shader=load(variant['source']['path']);declared={q['m_Name']:q for q in shader['m_ParsedForm']['m_PropInfo']['m_Props']}
            for t in contract['textures']:
                if t['name']=='_CameraDepthTexture':continue
                env=material['textures'].get(t['name']);identity=env['identity'] if env else None
                if identity:
                    tx=textures[(identity['cab'],identity['id'])]
                    row={k:tx[k] for k in ['name','width','height','mips','wrapU','wrapV','colorSpace','textureId']}
                    row['sourceIdentity']=identity
                else:
                    declared_default=declared.get(t['name'],{}).get('m_DefTexture',{}).get('m_DefaultName','white')
                    if declared_default not in ['white','black','']:
                        raise ValueError('Unknown actual default texture '+t['name']+'='+declared_default)
                    tx=defaults['black' if declared_default=='black' else 'white']
                    row={k:tx[k] for k in ['name','width','height','mips','wrapU','wrapV','colorSpace','textureId']}
                    row['declaredDefault']=declared_default or 'explicit-disabled-global-white'
                info[t['name']]=row
                row['sourceFilterMode']=tx.get('filter',1)
            code,audit=source_math(profile,asm,contract,p,info,r['sceneDefaults'])
            directory=out/'helpers'/key;directory.mkdir(parents=True);hlsl=directory/'source.hlsl';hlsl.write_text(code,encoding='utf8');helper=directory/'source.dxil'
            result=subprocess.run([str(dxc),'-T','ps_6_0','-E','main','-Ges','-Fo',str(helper),str(hlsl)],capture_output=True)
            if result.returncode:raise RuntimeError(result.stderr.decode('utf8',errors='replace'))
            hmod,_=executable(helper,dxc,False);audit_path=directory/'audit.json';save(audit_path,audit)
            stretch=p['renderer']['m_RenderMode']==1
            vertex_helper=None;vertex_mod=None
            if stretch:
                vertex_source=directory/'stretch.hlsl';vertex_source.write_text(stretch_hlsl(profile['properties']['m_Floats'].get('_DepthOffset',0)),encoding='utf8');vertex_helper=directory/'stretch.dxil'
                result=subprocess.run([str(dxc),'-T','vs_6_0','-E','main','-Ges','-Fo',str(vertex_helper),str(vertex_source)],capture_output=True)
                if result.returncode:raise RuntimeError(result.stderr.decode('utf8',errors='replace'))
                vertex_mod,_=executable(vertex_helper,dxc,False)
            rows=[];metadata_proof=None
            for member in carrier['members']:
                src=Path(member['path']);check(member);suffix=member['name'][len(family):];operation=None;dst=src
                if re.fullmatch(r'_Fwd(?:_Skin)?(?:@\[cl\])?\.vpo',suffix):operation='vertex'
                if re.fullmatch(r'_(?:Fwd|FwdSdw|FwdSSdw)(?:_\[A\])?\.ppo',suffix):operation='pixel'
                if operation:
                    apply_stretch=stretch and operation=='vertex' and '_Skin' not in suffix
                    ck=hashlib.sha256((member['sha256']+operation+(sha(helper) if operation=='pixel' else sha(vertex_helper) if apply_stretch else '')).encode()).hexdigest()
                    if ck not in cache:
                        stage=out/'programs'/ck;stage.mkdir(parents=True);sourcecopy=stage/src.name;sourcecopy.write_bytes(src.read_bytes());mod,_=executable(sourcecopy,dxc);old=copy.deepcopy(mod)
                        proof=source_transport(mod) if operation=='vertex' else source_rgba(mod,hmod,frame_reference)
                        if apply_stretch:proof['vertexSupplement']=append_vertex(mod,vertex_mod)
                        ir=stage/'native.ll';ir.write_text(mod.output(),encoding='utf8');dst=stage/('native.vpo' if operation=='vertex' else 'native.ppo');proof_path=stage/'proof-input.json';save(proof_path,proof)
                        item=dict(key=ck,operation=operation,source=pin(src),sourceCache=str(sourcecopy),ir=str(ir),irSha256=sha(ir),output=str(dst),rootSignature=str(sourcecopy.with_suffix(sourcecopy.suffix+'.rootsig')),proof=str(proof_path),helper=pin(helper) if operation=='pixel' else None)
                        reused=reuse.get((operation,item['source']['sha256'],item['irSha256']))
                        if reused:
                            old_item,old_proof=reused;dst.write_bytes(Path(old_item['output']).read_bytes());item['reused']=dict(verification=r['reuseProof'],program=old_proof,exactIrSha256=item['irSha256'])
                        compile.append(item);cache[ck]=item
                    dst=Path(cache[ck]['output'])
                elif src.suffix=='.metaparam':
                    bindings=audit['textureBindings'];raw,metadata_proof=append_textures(src.read_bytes(),[t['nativeName'] for t in bindings],[bool(t['colorSpace']) for t in bindings],linear_record=ref[152+3*48:200+3*48]);dst=out/'metadata'/(private+'.metaparam');dst.parent.mkdir(exist_ok=True);dst.write_bytes(raw)
                rows.append(dict(source=pin(src),sourceName=member['name'],privateName=private+suffix,output=str(dst),operation=operation))
            if sum(x['operation']=='vertex' for x in rows)!=4 or sum(x['operation']=='pixel' for x in rows)!=2 or metadata_proof is None:raise ValueError('Native SFX family coverage differs')
            row=dict(key=key,sourcePs=p['id'],sourceMaterial=material['identity'],privateFamily=private,newMatbin=private+'_M',nativeFamily=family,helper=pin(helper),audit=pin(audit_path),members=rows,metadataProof=metadata_proof,textureBindings=audit['textureBindings'],nativeBaseAlbedo=defaults['white']['name'],blend=2 if profile['properties']['m_Floats']['_DstBlend']==10 else 4,sourceCull=profile['properties']['m_Floats'].get('_Cull',0),stretch=stretch,vertexHelper=pin(vertex_helper) if vertex_helper else None,storageId=r['storageStart']+len(profiles))
            profiles.append(row);contexts[key]=row
        psmap.append(dict(sourcePsId=p['id'],name=p['name'],context=key,privateFamily=contexts[key]['privateFamily'],matbin=contexts[key]['newMatbin'],mtd=contexts[key]['newMatbin']+'.matxml',nativeModelId=r['modelStart']+len(psmap),sourceMaterial=material['identity'],samplers=[dict(type='S_A__Soft_NoLight_snp_Texture2D_0_AlbedoMap_0',path=contexts[key]['nativeBaseAlbedo']+'.tif')]+[dict(type=q['nativeName'],path=q['name']+'.tif') for q in contexts[key]['textureBindings']]))
    plan=dict(schema=r['schema'],state='NATIVE_SHADER_PREPARED',recipe=pin(recipe_path),profiles=profiles,sourcePsBindings=psmap,compile=compile,sourcePins=[r[k] for k in ['inventory','sourceMaterials','textures','nativeContracts','linearMetadataReference','dxc','nativeFrameReference']],carrier=carrier,gameplay=False)
    save(out/'plan.json',plan);save(out/'source-ps-materials.json',dict(schema='EldenNR.UnityVfx.PsMaterials.v1',bindings=psmap,profiles=len(profiles)))
    print('VFX_NATIVE_MATERIALS_PREPARED',len(profiles),'contexts',len(psmap),'PS',len(compile),'programs')

def verify(plan_path):
    plan=load(plan_path);r=load(check(plan['recipe']));dxc=Path(r['dxc']['path']);results=[]
    from unity_native_dxil import verify_appended_pixel_instructions
    for item in plan['compile']:
        if 'reused' in item:
            row=item['reused'];check(row['verification']);path=Path(item['output'])
            if sha(path)!=row['program']['sha256'] or sha(item['ir'])!=row['exactIrSha256']:raise ValueError('Reused compiled native shader differs')
            results.append(dict(row['program'],key=item['key'],output=str(path),reusedVerification=row['verification'],exactPreparedIrReused=True))
            continue
        original,_=executable(item['sourceCache'],dxc);path=Path(item['output']);current,_=executable(path,dxc);proof=load(item['proof']);body=current.body();recover=copy.deepcopy(current)
        if item['operation']=='vertex':
            if 'vertexSupplement' in proof:
                supplement=proof['vertexSupplement'];marker='  br label %xy_stretch_entry'
                if body.count(marker)!=1:raise ValueError('Compiled Stretch helper boundary differs')
                from unity_native_dxil import canonical_float_literals
                normalize=lambda s:'\n'.join(canonical_float_literals(x.split(';',1)[0].strip()) for x in s.splitlines() if x.split(';',1)[0].strip())
                if normalize(body[body.index(marker):].rsplit('}',1)[0])!=normalize(supplement['insertedCode']):raise ValueError('Compiled Stretch instructions differ')
                body=body[:body.index(marker)]+'  ret void\n}'
            ident=proof['outputId'];lines=[x for x in body.splitlines() if '%xy_age_' not in x and not re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(ident)+',',x)];restored='\n'.join(lines)
            for c in [2,3]:
                expect='%xy_age_normalized' if c==2 else '%xy_age_seed'
                if f'i8 {c}, float {expect})' not in body:raise ValueError('Compiled native age/birth transport differs')
        else:
            marker='  br label %xy_helper_entry'
            if body.count(marker)!=1:raise ValueError('Compiled source helper boundary differs')
            verify_appended_pixel_instructions(body,proof)
            for line in proof['alphaStores']:
                if line not in body:raise ValueError('Compiled source RGBA alpha stores differ')
            restored=body[:body.index(marker)]+'  ret void\n}'
        recover.prefix=recover.prefix.replace(recover.body(),restored)
        if canonical(recover)!=canonical(original):raise ValueError('Compiled native source inverse differs')
        if chunks(path)['RTS0']!=chunks(item['sourceCache'])['RTS0']:raise ValueError('Native root signature changed')
        for stage in ['input','output']:
            old,new=sig_rows(original,stage),sig_rows(current,stage)
            if any(new.get(k)!=v for k,v in old.items()):raise ValueError('Native signature changed')
        results.append(dict(key=item['key'],operation=item['operation'],output=str(path),sha256=sha(path),nativeInstructionInverseExact=True,nativeRootExact=True,sourceHelperInstructionsExact=item['operation']=='pixel'))
    for pinrow in plan['sourcePins']:check(pinrow)
    report=dict(schema='EldenNR.UnityVfx.NativeShaderProof.v1',state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',profiles=len(plan['profiles']),sourceSystems=len(plan['sourcePsBindings']),programs=results,gameplay=False)
    save(Path(plan_path).parent/'verified.json',report)
    print('VFX_NATIVE_STATIC_PASS',len(results),'programs')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('mode',choices=['prepare','verify']);p.add_argument('input');a=p.parse_args();(prepare if a.mode=='prepare' else verify)(a.input)
