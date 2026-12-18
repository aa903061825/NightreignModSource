"""Patch only source renderer consumers over a frozen passing native plan.

The pixel program, textures, source clocks and original source inventory remain
unchanged. Public renderer semantics are explicit candidate mappings; angle
curves come from the same finite, pinned source particle IR used by FXR.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,math,struct,subprocess
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_native_dxil import source_transport
from material_vertex import renderer_hlsl,append_vertex

def f32(x):return struct.unpack('<f',struct.pack('<f',x))[0]
def value_at(row,t):
    keys=row['samples']
    if t<=keys[0][0]:return keys[0][1]
    for (ta,a),(tb,b) in zip(keys,keys[1:]):
        if t<=tb:
            u=(t-ta)/(tb-ta);return [x+(y-x)*u for x,y in zip(a,b)]
    return keys[-1][1]

def euler_rows(particles):
    unique={};maximum=0;checked=0
    for p in particles:
        seed=f32(p['birthRandom']);keys=[]
        for s in p['samples']:
            pair=[f32(s['normalizedAge']),list(map(f32,s['rotationEulerRadians']))]
            if keys and pair[0]==keys[-1][0]:
                if max(abs(a-b) for a,b in zip(pair[1],keys[-1][1]))>2e-5:raise ValueError('Angle curve cannot merge a float32 time')
                continue
            keys.append(pair)
        if all(k[1]==keys[0][1] for k in keys):keys=[[0,keys[0][1]],[1,keys[0][1]]]
        row=dict(seed=seed,samples=keys,sourceUids=[p['uid']])
        if seed in unique:
            old=unique[seed]
            for t in sorted(set(k[0] for k in row['samples']+old['samples'])):
                err=max(abs(a-b) for a,b in zip(value_at(old,t),value_at(row,t)))
                if err>2e-5:raise ValueError('Renderer contexts alias incompatible source Euler curves at one birth scalar')
                maximum=max(maximum,err)
            old['sourceUids'].append(p['uid'])
        else:unique[seed]=row
        selected=unique[seed]
        for s in p['samples']:
            err=max(abs(a-b) for a,b in zip(value_at(selected,f32(s['normalizedAge'])),s['rotationEulerRadians']))
            if err>2e-5:raise ValueError('Frozen renderer angle drift exceeds the declared float32 bound')
            maximum=max(maximum,err);checked+=1
    rows=sorted(unique.values(),key=lambda r:r['seed'])
    gaps=[b['seed']-a['seed'] for a,b in zip(rows,rows[1:])]
    if gaps and min(gaps)<2e-6:raise ValueError('Authored source birth scalars are too close for an unambiguous partition')
    return rows,dict(sourceParticles=len(particles),uniqueSeeds=len(rows),checkedAngleSamples=checked,
        maximumAngleErrorRadians=maximum,maximumAllowedRadians=2e-5,minimumSeedGap=min(gaps) if gaps else None,
        interpolation='Exact existing frozen-IR piecewise-linear Euler interpolation, quantized to native float32. No new RNG or continuous native-Unity solver claim.',
        seedSelection='Nearest partition of the finite authored birth scalars; native b11[0].z. Unknown populations are not supported.')

def render_contract(renderer,particles):
    mode=renderer['m_RenderMode'];alignment=renderer['m_RenderAlignment']
    kind='MeshViewPivot' if mode==4 and alignment==0 else 'FreeformStretch' if mode==1 and renderer['m_FreeformStretching'] else 'LegacyStretch' if mode==1 else 'SourceLocalRetained'
    c=dict(kind=kind,renderMode=mode,alignment=alignment,pivot=renderer['m_Pivot'],
        freeform=renderer['m_FreeformStretching'],rotateWithDirection=renderer['m_RotateWithStretchDirection'],
        allowRoll=renderer['m_AllowRoll'],cameraVelocityScale=renderer['m_CameraVelocityScale'])
    if not c['allowRoll']:raise ValueError('The actual source requires a reviewed no-roll mapping')
    if c['cameraVelocityScale']!=0:raise ValueError('Nonzero source camera velocity is outside this frozen renderer input')
    if kind=='FreeformStretch':
        lengths=[s['stretch']['signedLength'] for p in particles for s in p['samples']]
        signs={1 if x>0 else -1 if x<0 else 0 for x in lengths}
        if len(signs)!=1 or 0 in signs:raise ValueError('This source requires a fixed observed Stretch length sign')
        c['signedLengthSign']=signs.pop()
    return c

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!='EldenNR.UnityVfx.RendererPatch.v1':raise ValueError('Unknown renderer patch recipe')
    out=Path(r['output']).resolve()
    if out.exists():raise FileExistsError('Fresh renderer output required')
    previous=load(check(r['frozenPlan']));verified=load(check(r['frozenProof']));packed=load(check(r['frozenPacked']))
    if verified['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING':raise ValueError('Passing frozen shader proof required')
    oldrecipe=load(check(previous['recipe']))
    if oldrecipe['dxc']!=r['dxc'] or oldrecipe['sdk']!=r['sdk']:raise ValueError('Frozen SDK dependencies changed')
    reservation=load(r['reservationReport'])
    if reservation['status']!='PASS' or not reservation['committed']:raise ValueError('Committed typed Reserve receipt required')
    for namespace,name in [('ShaderFamily',r['independentFamily']),('MatbinName',r['independentFamily']+'_M')]:
        if not any(x['namespace']==namespace and str(x.get('reservation',{}).get('start','')).casefold()==name.casefold() for x in reservation['results']):raise ValueError('New private name lacks typed reservation '+namespace)
    for physical in ['shader/shaderbdle.shaderbdlebnd.dcx','material/allmaterial.matbinbnd.dcx']:
        if not any(x['namespace']=='BinderMember' and x.get('reservation',{}).get('scope')==physical and x['reservation']['start']<=r['independentStorageId']<=x['reservation']['end'] for x in reservation['results']):raise ValueError('New private storage slot lacks its exact reservation scope')
    inventory=load(check(r['inventory']));scene=load(check(r['scene']));dxc=check(r['dxc'])
    byps={str(p['id']):p for p in inventory['particles']};particles={}
    for p in scene['particles']:particles.setdefault(str(p['sourcePsId']),[]).append(p)
    oldprofiles={p['key']:p for p in previous['profiles']};groups={};bindings=copy.deepcopy(previous['sourcePsBindings'])
    for b in bindings:
        ps=byps[b['sourcePsId']];c=render_contract(ps['renderer'],particles[b['sourcePsId']])
        descriptor=json.dumps(c,sort_keys=True,separators=(',',':'));group=(b['context'],descriptor)
        groups.setdefault(group,dict(base=b['context'],contract=c,sourcePsIds=[]))['sourcePsIds'].append(b['sourcePsId'])
    plan=copy.deepcopy(previous);plan['recipe']=pin(recipe_path);plan['compile']=[];plan['profiles']=[]
    for item in previous['compile']:
        proof=next(p for p in verified['programs'] if p['output']==item['output'])
        if sha(item['output'])!=proof['sha256'] or sha(item['ir'])!=item['irSha256']:raise ValueError('Frozen native shader evidence changed')
        row=copy.deepcopy(item);row['reused']=dict(verification=r['frozenProof'],program=proof,exactIrSha256=item['irSha256'])
        plan['compile'].append(row)
    out.mkdir(parents=True);group_rows={};new_count=0;cache={};contracts=[]
    for g in groups.values():
        old=oldprofiles[g['base']];c=g['contract'];profile=copy.deepcopy(old)
        primary=old['sourcePs'] in g['sourcePsIds']
        if not primary:
            if c['kind']!='FreeformStretch' or c['rotateWithDirection'] or new_count:raise ValueError('Only the actual second fire renderer contract is reserved')
            new_count+=1;profile.update(key=g['base']+'_v7_independent',privateFamily=r['independentFamily'],newMatbin=r['independentFamily']+'_M',storageId=r['independentStorageId'])
            for member in profile['members']:member['privateName']=member['privateName'].replace(old['privateFamily'],profile['privateFamily'],1)
        profile['previousContext']=g['base'];profile['rendererContract']=c;profile['sourceRendererPsIds']=g['sourcePsIds']
        changed=c['kind'] in ['MeshViewPivot','FreeformStretch'];profile['rendererPatched']=changed
        if changed:
            source_particles=[p for pid in g['sourcePsIds'] for p in particles[pid]]
            eulers,evidence=euler_rows(source_particles);directory=out/'renderer-helpers'/profile['key'];directory.mkdir(parents=True)
            audit=dict(schema='UnityVfxPort.RendererCandidate.v1',sourceContract=c,sourcePsIds=g['sourcePsIds'],curveEvidence=evidence,curves=eulers,
                nativeInputs='Existing b5 object matrix center/column lengths, b8 inverse-view/projection, b4 instance, b10/t25 instance lookup and b11 seed/age',
                pixelMath='Unchanged exact previously verified source fragment programs',
                mapping='Explicit camera-plane/size-relative pivot/freeform affine candidate; Unity native CPP exact ordering unavailable')
            save(directory/'source-curves.json',audit)
            floats={x['Key']:x['Value'] for x in next(m for m in inventory['materials'] if m['identity']['id']==profile['sourceMaterial']['id'])['fields']['m_SavedProperties']['m_Floats']}
            code=renderer_hlsl(c,eulers,floats.get('_DepthOffset',0));hlsl=directory/'renderer.hlsl';hlsl.write_text(code,encoding='utf8');helper=directory/'renderer.dxil'
            result=subprocess.run([str(dxc),'-T','vs_6_0','-E','main','-Ges','-Fo',str(helper),str(hlsl)],capture_output=True)
            if result.returncode:raise RuntimeError(result.stderr.decode('utf8',errors='replace'))
            hmod,_=executable(helper,dxc,False)
            profile['vertexHelper']=pin(helper);profile['rendererAudit']=pin(directory/'source-curves.json')
            for member in profile['members']:
                if member['operation']!='vertex' or '_Skin' in member['sourceName']:continue
                ck=hashlib.sha256((member['source']['sha256']+sha(helper)).encode()).hexdigest()
                if ck not in cache:
                    stage=out/'programs'/ck;stage.mkdir(parents=True);src=check(member['source']);sourcecopy=stage/src.name;sourcecopy.write_bytes(src.read_bytes());mod,_=executable(sourcecopy,dxc)
                    proof=source_transport(mod)
                    proof['vertexSupplement']=append_vertex(mod,hmod,dict(scope='Actual non-skinned source renderer candidate',rendererContract=c,curveEvidence=evidence,
                        camera='Native inverse-view camera plane; source XYZ draw angles retained in Z-X-Y order',
                        longAxis='Signed native object worldY length projected to camera plane in freeform branch' if c['kind']=='FreeformStretch' else 'Source Mesh camera-plane draw with independent XYZ particle rotation',
                        degenerateViewFallback='Finite native camera up',sourceCppExact=False))
                    ir=stage/'native.ll';ir.write_text(mod.output(),encoding='utf8');dst=stage/'native.vpo';proof_path=stage/'proof-input.json';save(proof_path,proof)
                    item=dict(key=ck,operation='vertex',source=member['source'],sourceCache=str(sourcecopy),ir=str(ir),irSha256=sha(ir),output=str(dst),rootSignature=str(sourcecopy.with_suffix(sourcecopy.suffix+'.rootsig')),proof=str(proof_path),helper=None)
                    plan['compile'].append(item);cache[ck]=item
                member['output']=cache[ck]['output']
        elif c['kind']=='LegacyStretch':
            profile['rendererAudit']=dict(consumer='Existing passing legacy worldY/camera-cross supplement',freeform=False,rotateWithDirection=c['rotateWithDirection'],sourceCameraVelocityScale=0,
                decision='Explicit legacy branch; original native programs and source width/length retained. Freeform-independent rotation is not used in this source branch.')
        else:profile['rendererAudit']=dict(consumer='Retained source-local node transforms and native orientation2',sourceCpuRollExact=False)
        plan['profiles'].append(profile)
        for pid in g['sourcePsIds']:
            group_rows[pid]=profile
            contracts.append(dict(sourcePsId=pid,context=profile['key'],sourceRenderer=byps[pid]['renderer'],consumer=c['kind'],consumerAudit=profile.get('rendererAudit')))
    if new_count!=1 or len(cache)!=8:raise ValueError('Frozen real-input renderer delta coverage changed')
    for b in bindings:
        p=group_rows[b['sourcePsId']]
        b.update(context=p['key'],privateFamily=p['privateFamily'],matbin=p['newMatbin'],mtd=p['newMatbin']+'.matxml')
    plan.update(sourcePsBindings=bindings,sourcePins=previous['sourcePins']+[r['frozenPlan'],r['frozenProof'],r['frozenPacked'],r['scene'],pin(r['reservationReport'])],
        rendererDelta=dict(changedProfiles=sum(p['rendererPatched'] for p in plan['profiles']),newProfiles=new_count,newNativePrograms=len(cache),reusedNativePrograms=len(previous['compile']),
            sourcePixelBytesUnchanged=True,sourceBirthAndLifetimeUnchanged=True,sourceGeometryUnchanged=True,candidateSourceCppExact=False),
        frozenPacked=r['frozenPacked'])
    save(out/'plan.json',plan);save(out/'renderer-contracts.json',dict(schema='UnityVfxPort.NativeRendererContracts.v1',scene=r['scene'],systems=contracts,delta=plan['rendererDelta']))
    save(out/'source-ps-materials.json',dict(schema='EldenNR.UnityVfx.PsMaterials.v1',bindings=bindings,profiles=len(plan['profiles'])))
    print('V7_RENDERERS_PREPARED',json.dumps(plan['rendererDelta']))

if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('recipe');args=parser.parse_args();prepare(args.recipe)
