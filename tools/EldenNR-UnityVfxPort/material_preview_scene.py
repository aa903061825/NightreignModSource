"""Compose the selected production fire histories without changing source IR."""
import argparse,copy,json
from pathlib import Path
from material_build import load,save,pin,check

def build(recipe_path):
    r=load(recipe_path)
    if r['schema']=='EldenNR.UnityVfx.SelectedCommonPreviewScene.v1':
        return build_common(r,recipe_path)
    if r['schema']!='EldenNR.UnityVfx.SelectedPreviewScene.v1':raise ValueError('Unknown preview scene recipe')
    old=load(check(r['sourceScene']));target=load(check(r['targetFireInputs']));out=Path(r['output'])
    if out.exists():raise FileExistsError('Fresh selected-preview IR required')
    ids={'-3654834835427395277','-5528312190548477645','2594129957508184371'}
    if len(old['particles'])!=326 or len(target['particles'])!=47 or {p['sourcePsId'] for p in target['particles']}!=ids:raise ValueError('Frozen actual source/target population differs')
    replaced=[p for p in old['particles'] if str(p.get('sourcePsId',p['emitterId'])) in ids]
    retained=[p for p in old['particles'] if str(p.get('sourcePsId',p['emitterId'])) not in ids]
    if len(replaced)!=15:raise ValueError('Original source parent-limited fire history changed')
    scene=copy.deepcopy(old);scene['particles']=retained+copy.deepcopy(target['particles'])
    scene['selectedPreviewAdapter']=dict(source=r['sourceScene'],fire=r['targetFireInputs'],originalSourceFireUids=[p['uid'] for p in replaced],retainedNonFireHistoriesExact=True,
        productionFireBirths=47,visibleProductionFireBirths=35,invisibleAfterHardWindow=12,
        originalCleanupDurationPreserved=old['durationSeconds'],sourceActualHistoriesReadOnly=True)
    scene['randomPolicy']=dict(originalNonFire=old['randomPolicy'],fire='Actual production source uint32 seeds/property lanes; exact float32 independent keys are transport identities only, never substituted random uniforms')
    scene['dynamicsPolicy']=dict(originalNonFire=old['dynamicsPolicy'],fire=target['productionFunctions'],limits=target['limits'])
    save(out,scene)
    check(r['sourceScene']);check(r['targetFireInputs'])
    save(out.with_suffix('.proof.json'),dict(schema=r['schema'],state='TARGET_PRODUCTION_SCENE_COMPOSITION_PASS',output=pin(out),sourceScene=r['sourceScene'],targetFireInputs=r['targetFireInputs'],originalParticles=326,retainedNonFireHistories=311,replacedOriginalFire=15,newProductionFire=47,totalHistories=len(scene['particles']),originalDefinitionAndCleanupInverseExact=True,gameplay=False))
    print('TARGET_PRODUCTION_SCENE_COMPOSITION_PASS histories=358 retained=311 fire=47')

def build_common(r,recipe_path):
    """Replace only actual retained Mesh histories; preserve fire exactly."""
    old=load(check(r['sourceScene']));target=load(check(r['targetInputs']));out=Path(r['output'])
    if out.exists():raise FileExistsError('Fresh selected Common preview IR required')
    ids={p['sourcePsId'] for p in target['particles']}
    if len(old['particles'])!=358 or len(target['particles'])!=33 or len(ids)!=17 or any(p['rendererMode']!=4 for p in target['particles']):
        raise ValueError('Actual frozen Common producer population differs')
    replaced=[p for p in old['particles'] if str(p.get('sourcePsId',p['emitterId'])) in ids]
    retained=[p for p in old['particles'] if str(p.get('sourcePsId',p['emitterId'])) not in ids]
    if len(replaced)!=33:raise ValueError('Original retained Mesh history differs')
    scene=copy.deepcopy(old);scene['particles']=retained+copy.deepcopy(target['particles'])
    scene['selectedCommonPreviewAdapter']=dict(sourceScene=r['sourceScene'],actualProducer=r['targetInputs'],replacedOriginalUids=[p['uid'] for p in replaced],retainedOtherHistoriesExact=True,actualCommonBirths=33,actualSystems=17,sourceActualHistoriesReadOnly=True,originalCleanupDurationPreserved=old['durationSeconds'])
    scene['randomPolicy']=dict(previous=old['randomPolicy'],remainingCommon='Actual production per-lane uint32 seeds; float32 keys identify finite births only')
    scene['dynamicsPolicy']=dict(previous=old['dynamicsPolicy'],remainingCommon=target['productionFunctions'],limits=target['limits'])
    save(out,scene);check(r['sourceScene']);check(r['targetInputs'])
    verify=load(out)
    if [p for p in verify['particles'] if str(p.get('sourcePsId',p['emitterId'])) not in ids]!=retained:raise ValueError('Any unrelated particle history changed')
    for key in ['durationSeconds','definitions','emitterInstances','control']:
        if key in old and verify.get(key)!=old[key]:raise ValueError('Any source definitions, lifecycle or emitter ownership changed')
    save(out.with_suffix('.proof.json'),dict(schema=r['schema'],state='ACTUAL_REMAINING_COMMON_SCENE_COMPOSITION_PASS',sourceScene=r['sourceScene'],targetInputs=r['targetInputs'],output=pin(out),replacedHistories=33,retainedHistories=len(retained),sourceSystems=17,totalHistories=358,allOtherHistoriesAndLifecycleExact=True,gameplay=False))
    print('COMMON_PRODUCTION_SCENE_PASS histories=358 replaced=33 retained=325')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('recipe');build(p.parse_args().recipe)
