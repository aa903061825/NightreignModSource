"""Opt-in source VFX display ABI gate over actual candidate shader members."""
from __future__ import annotations
import json,pathlib,subprocess,sys,re,hashlib
PROJECT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(PROJECT/'tools/EldenNR-UnityVfxPort'))
from material_build import load,check,sha,executable
from build_burn_ir import intval
from combined_pass import signature

def audit(candidate,profile_path,output):
    profile=load(profile_path);output=pathlib.Path(output).resolve()
    if profile['schema']!='EldenNR.SourceEffectDisplayAudit.v1':raise ValueError('Unknown source display profile')
    dxc=check(profile['dxc'])
    for pin in profile['dependencies']:check(pin)
    subprocess.run([profile['pwsh'],'-NoProfile','-File',str(pathlib.Path(__file__).with_suffix('.ps1')),
                    '-CandidateRoot',str(pathlib.Path(candidate).resolve()),'-ProfilePath',str(pathlib.Path(profile_path).resolve()),'-OutputRoot',str(output)],check=True,capture_output=True)
    actual=load(output/'actual-programs.json');items=[];failures=[]
    failures.extend(actual['errors'])
    for item in actual['programs']:
        errors=[]
        if sha(item['path'])!=item['expectedSha256']:errors.append('Actual member differs from the source/SDK/inverse-proved program')
        module,_=executable(item['path'],dxc);body=module.body()
        if item['operation']=='pixel':
            if '  br label %xy_identity_guard' not in body:
                errors.append('No source integer-codebook guard before helper math')
                prefix=body.split('  br label %xy_helper_entry',1)[0]
            else:
                prefix=body.split('  br label %xy_identity_guard',1)[0]
                guard=body.split('xy_identity_guard:',1)[1].split('xy_identity_unknown:',1)[0]
                indices=[float(s) for s in re.findall(r'fcmp oeq float %xy_guard_index, ([^\s]+)',guard)]
                if set(indices)!={k*1024 for k in item['legalKeys']} or len(indices)!=len(item['legalKeys']):errors.append('Source codebook legal indices differ')
                if '%xy_guard_index = call float @dx.op.unary.f32(i32 26, float %xy_guard_scaled)' not in guard or '%xy_guard_scaled = fmul float %xy_guard_raw, 1.024000e+03' not in guard:errors.append('Source identity does not use round_ne(key*1024)')
                color=signature(module,'input').get(('!"COLOR"',(0,)))
                if color is None or f'i32 {intval(color[0])}, i32 0, i8 3, i32 undef)' not in guard:errors.append('Source identity guard reads the wrong varying field')
                unknown=body.split('xy_identity_unknown:',1)[1].split('xy_helper_entry:',1)[0]
                zero_stores=re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+), i32 0, i8 ([0-3]), float 0.000000e\+00\)',unknown)
                if set(zero_stores)!={(str(t),str(c)) for t in [0,1] for c in range(4)} or '  ret void' not in unknown:errors.append('Unknown particle identity can reach a nontransparent fallback')
            if any('i1 false)' not in line for line in prefix.splitlines() if 'call void @dx.op.discard(' in line):errors.append('Native donor rejection can clip source transparency before helper math')
        else:
            if item.get('vertexContract','AffineIdentity')=='FrozenMatrixClock':
                # Exact approved bytes are mandatory above. The maintenance
                # proof checks source helper identity/matrix arithmetic and
                # compiled inverse; this gate also checks the actual b5 ABI.
                if module.cb(5)[1] is None:errors.append('Matrix clock has no actual native b5 object-matrix producer')
                if '  br label %xy_stretch_entry' not in body:errors.append('Matrix clock source-shape helper is missing')
            elif '  %xy_identity_0_index = call float @dx.op.unary.f32(i32 26, float %xy_identity_0_scaled)' not in body:errors.append('Affine source identity is compared without integer decoding')
        items.append(dict(family=item['family'],member=item['privateName'],status='FAIL' if errors else 'PASS',errors=errors))
        failures.extend(item['privateName']+': '+error for error in errors)
    if len(actual['programs'])!=profile['expectedPrograms']:failures.append('Actual private display program coverage differs')
    clock_result=None
    if profile.get('matrixClock'):
        try:
            clock=profile['matrixClock'];leaf=actual.get('matrixClock')
            if not leaf:raise ValueError('Actual matrix-clock FXR is absent')
            if sha(leaf['path'])!=leaf['expectedSha256']:raise ValueError('Actual matrix-clock FXR differs from its protected producer proof')
            recipe=load(check(clock['producerVerificationRecipe']))
            recipe['actualFxr']=dict(path=leaf['path'],sha256=sha(leaf['path']))
            recipe_path=output/'actual-matrix-clock-verification.json'
            report_path=output/'actual-matrix-clock-verified.json'
            recipe_path.write_text(json.dumps(recipe,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
            subprocess.run([clock['node'],str(PROJECT/'tools/EldenNR-UnityVfxPort/Verify-FxrMatrixClock.mjs'),str(recipe_path),str(report_path)],check=True,capture_output=True)
            clock_result=load(report_path)
            if clock_result['status']!='MATRIX_CLOCK_TYPED_PRODUCER_AND_PROTECTED_TIMING_PASS':raise ValueError('Actual matrix-clock protected timing readback failed')
        except Exception as error:
            failures.append('matrix-clock producer: '+str(error))
            clock_result=dict(status='FAIL',error=str(error))
    return dict(schema='EldenNR.SourceEffectDisplayAuditResult.v1',status='FAIL' if failures else 'PASS',candidate=actual['candidate'],caseCount=len(items),failureCount=len(failures),programs=items,matrixClock=clock_result,errors=failures,gameplay=False,boundary='Pinned source, compiled display ABI and actual member checks; visual/runtime acceptance remains separate.')

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser();parser.add_argument('--candidate',required=True);parser.add_argument('--profile',required=True);parser.add_argument('--output',required=True);parser.add_argument('--report',required=True);args=parser.parse_args()
    try:result=audit(args.candidate,args.profile,args.output)
    except Exception as error:result=dict(status='FAIL',errors=[str(error)],failureCount=1,gameplay=False)
    pathlib.Path(args.report).write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    print(result['status'],'source-effect-display',result.get('caseCount'),result.get('failureCount'))
    sys.exit(0 if result['status']=='PASS' else 1)
