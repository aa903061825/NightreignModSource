"""Selected source TAE import and exact or source-bound recovery derivatives."""
import importlib.util
import math
from pathlib import Path
import xml.etree.ElementTree as ET
import port_gates as g


def locked(ref):
    path=Path(ref['path']).resolve()
    if g.digest(path)!=ref['sha256']:raise ValueError('Stale animation derivation input: '+str(path))
    return path


def transform_key(record):
    return tuple((f.get('name'),tuple(int(x.get('hex')[1:],16) for x in f[0])) for f in record)


def derived_motion(entry,left,right,work):
    """Bind actual imported source, inverse SDK sampling, and final tail readback.

    Reports cannot waive equality: original source semantics, sampled output,
    active samples, binding and the actual candidate's complete typed values
    are independently compared. Unchanged stages retain the original gate.
    """
    d=entry['derivedPhysical']
    sp=importlib.util.spec_from_file_location('source_gate_tail',g.PROJECT/'tools/HavokAnimationMirror/Blend-AnimationTail.py')
    t=importlib.util.module_from_spec(sp);sp.loader.exec_module(t)
    initial=locked(d['transcodedInput'])
    xml=initial.with_suffix('.xml')
    if not xml.exists():raise ValueError('Source transcode typed readback is missing')
    if left is None or t.hk.semantic(xml)!=left:raise ValueError('Derivation starts from another source physical clip')
    sampling=d['sampling']
    if len(sampling)!=2:raise ValueError('Recovery derivation requires two inverse SDK mirror bakes')
    previous=initial;identity=None;last=None
    for stage in sampling:
        req=g.read(locked(stage['request']));rep=g.read(locked(stage['report']))
        if req.get('schema')!='EldenNR.HavokMirrorBake.v1' or rep.get('schema')!='EldenNR.HavokMirrorBakeReport.v1':
            raise ValueError('Unknown source sampling certificate')
        if Path(req['input']).resolve()!=previous or req['inputSha256']!=g.digest(previous):
            raise ValueError('Source sampling chain is disconnected')
        for name in ('skeleton','sourceRegistry','targetRegistry'):
            if g.digest(req[name])!=req[name+'Sha256']:raise ValueError('Stale sampling authority: '+name)
        current=(req['axis'],req['skeletonSha256'])
        if req['axis'] not in ('x','y','z') or identity is not None and current!=identity:
            raise ValueError('Source sampling is not an inverse pair on the same rig')
        identity=current
        if (rep['status']!='PASS' or rep['engineSha256']!=t.hk.ENGINE_SHA256 or not rep['completeReachableTypedValueReadback']
            or rep['inputSha256']!=req['inputSha256'] or Path(rep['output']).resolve()!=Path(req['output']).resolve()
            or rep['outputSha256']!=g.digest(req['output'])):
            raise ValueError('Sampling report does not bind its actual files')
        previous=Path(req['output']).resolve();last=req
    sample=locked(d['sampleXml'])
    if sample!=(Path(last['work'])/'sdk-mirror.xml').resolve():raise ValueError('Sample XML does not belong to the source sampling chain')
    root,types,_=t.hk.load_xml(sample)
    container=t.obj(root,types,'hkaAnimationContainer')
    skeletons=t.field(container,'skeletons');attrs=dict(skeletons.attrib);skeletons.clear();skeletons.attrib.update(attrs);skeletons.set('count','0')
    work=Path(work);work.mkdir(parents=True,exist_ok=True)
    stripped=work/(g.digest(sample)+'-without-rig.xml')
    ET.ElementTree(root).write(stripped,encoding='utf8',xml_declaration=True)
    restored=Path(last['work'])/'readback/nr-payload.hkx'
    if g.digest(restored)!=g.digest(previous) or t.hk.semantic(stripped)!=t.hk.semantic(restored.with_suffix('.xml')):
        raise ValueError('Sampled XML differs from its restored game payload')
    req=g.read(locked(d['tailRequest']));rep=g.read(locked(d['tailReport']))
    if Path(req['input']).resolve()!=sample or req['inputSha256']!=g.digest(sample):
        raise ValueError('Tail derivation uses another sampled source')
    if g.digest(req['donor'])!=req['donorSha256'] or g.digest(req['registry'])!=req['registrySha256']:
        raise ValueError('Stale tail donor or registry')
    if (rep['status']!='PASS' or not rep['typedReadbackExact'] or rep['inputSha256']!=req['inputSha256']
        or Path(rep['output']).resolve()!=Path(req['output']).resolve() or rep['outputSha256']!=g.digest(req['output'])):
        raise ValueError('Tail report does not bind its actual files')
    planned=Path(req['work'])/'planned.xml';rb=Path(req['work'])/'readback.hkx'
    if g.digest(rb)!=g.digest(req['output']) or t.hk.semantic(planned)!=t.hk.semantic(rb.with_suffix('.xml')):
        raise ValueError('Tail typed encode/readback differs')
    src,st,_=t.hk.load_xml(sample);dst,dt,_=t.hk.load_xml(rb.with_suffix('.xml'))
    a=t.obj(src,st,'hkaInterleavedUncompressedAnimation');b=t.obj(dst,dt,'hkaInterleavedUncompressedAnimation')
    tracks=int(t.field(a,'numberOfTransformTracks').get('value'))
    old,new=t.field(a,'transforms'),t.field(b,'transforms');frames=len(old)//tracks
    duration=t.exactreal(t.field(a,'duration'));start=req['blendStart']
    if isinstance(start,bool) or not isinstance(start,(int,float)) or not math.isfinite(start) or not 0<start<duration:
        raise ValueError('Invalid source recovery start')
    if len(old)!=len(new) or t.exactreal(t.field(b,'duration'))!=duration:
        raise ValueError('This derivation contract preserves source duration/frame count')
    prefix=[f for f in range(frames) if duration*f/(frames-1)<=start+1e-5]
    if any(transform_key(old[f*tracks+i])!=transform_key(new[f*tracks+i]) for f in prefix for i in range(tracks)):
        raise ValueError('Source pre-recovery samples changed')
    for name in ('numberOfTransformTracks','numberOfFloatTracks','floats','annotationTracks'):
        if ET.tostring(t.field(a,name))!=ET.tostring(t.field(b,name)):
            raise ValueError('Source animation metadata changed: '+name)
    old_binding=t.obj(src,st,'hkaAnimationBinding');new_binding=t.obj(dst,dt,'hkaAnimationBinding')
    # The animation pointer legitimately points at the edited record and its
    # serialization object ID changes after removing the embedded rig. Every
    # other binding field must retain its exact typed value.
    if [f.get('name') for f in old_binding]!=[f.get('name') for f in new_binding]:
        raise ValueError('Source binding fields changed')
    for f in old_binding:
        if f.get('name')=='animation':continue
        if ET.tostring(t.field(old_binding,f.get('name')))!=ET.tostring(t.field(new_binding,f.get('name'))):
            raise ValueError('Source binding changed: '+f.get('name'))
    same=right is not None and right==t.hk.semantic(rb.with_suffix('.xml'))
    return same,f'实际源 Import、双次逆镜采样、{len(prefix)}帧原动作和最终收招类型值闭合' if same else '最终物理动作未使用实际源 Import 的已验证收招派生'


def audit(pk, candidate, base, profile, work):
    plan = g.read(profile)
    if plan.get('schema') != 'EldenNR.SourceAnimationPhysical.v1':
        raise ValueError('Unknown source-animation profile')
    source_root = Path(plan['sourceRoot'])
    for relative, expected in plan['sourceInputs'].items():
        if Path(relative).is_absolute() or '..' in Path(relative).parts:
            raise ValueError('Unsafe source input path')
        if g.digest(source_root / relative) != expected:
            raise ValueError('Source-animation preimage differs: ' + relative)
    if 'chr/c0000.anibnd.dcx' not in plan['sourceInputs']:
        raise ValueError('Actual source TAE binder must be hash-locked')
    source = g.AnimationReader(pk, [source_root], Path(work) / 'source', 'er')
    target = g.AnimationReader(pk, [Path(candidate), Path(base)], Path(work) / 'target')
    graph = g.effective_file([candidate, base], 'chr/c0000.behbnd.dcx')
    nodes = g.graph_inventory(graph, Path(work) / 'graph')['Nodes']
    checks = plan.get('checks', [])
    if not checks:
        raise ValueError('No selected physical animation checks')
    seen, items = set(), []
    for entry in checks:
        logical = tuple(entry['sourceLogical'])
        selected = tuple(entry['targetLogical'])
        if (logical, selected) in seen:
            raise ValueError('Duplicate physical animation check')
        seen.add((logical, selected))
        actual_source = g.resolve_physical(source.tae, *logical)
        actual_target = g.resolve_physical(target.tae, *selected)
        if actual_source != tuple(entry['expectedSourcePhysical']):
            raise ValueError('Actual source import differs from selected contract')
        source_name = g.clip_name(actual_source) + '.hkx'
        owning_banks = [source_root / rel for rel in plan['sourceInputs']
                        if rel.endswith('.anibnd.dcx') and source_name in g.memberlist(source_root / rel, work)]
        if len(owning_banks) != 1:
            raise ValueError('Source physical member must have one hash-locked owning bank')
        selected_name = g.clip_name(selected)
        if not any(c.get('m_animationName') == selected_name
                   for n in nodes for c in n['Children']):
            raise ValueError('Selected target logical clip has no actual Behavior consumer')
        left = source.physical(actual_source)
        right = target.physical(actual_target)
        if entry.get('derivedPhysical'):
            same,message=derived_motion(entry,left,right,Path(work)/'derived'/selected_name)
        else:
            same = left is not None and right is not None and left == right
            message='实际源 Import 与最终物理动作的完整类型值相等' if same else '最终物理动作与实际源 TAE Import 指向的动作不相等'
        items.append(dict(level='PASS' if same else 'FAIL', check='anim-source-physical',
                          object=selected_name, sourceLogical=g.clip_name(logical),
                          sourcePhysical=g.clip_name(actual_source), targetPhysical=g.clip_name(actual_target),
                          message=message))
    return items
