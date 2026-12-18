"""Remove an explicit common planar pose displacement from body and attachments.

This edits sampled local transforms only. It does not create actor root motion,
retime a clip, change rotations, or infer an attachment/animation identity.
"""
import argparse
import copy
import importlib.util
import json
import pathlib

import numpy as np

_spec = importlib.util.spec_from_file_location(
    'unity_transform_import', pathlib.Path(__file__).with_name('Import-UnityTransformAnimation.py'))
u = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(u)


def need(value, message):
    if not value:
        raise ValueError(message)


def exact(a, b):
    return np.array_equal(np.asarray(a, dtype='<f4').view('<u4'),
                          np.asarray(b, dtype='<f4').view('<u4'))


def samples(pin, frames, duration, bones):
    obj = u.read(u.pin(pin))
    need(obj['schema'] == 'EldenNR.SampledTransforms.v1'
         and obj['frames'] == frames and abs(obj['duration'] - duration) < 1e-9
         and obj['boneIndices'] == list(range(bones)), 'Sample timing/binding differs')
    values = np.asarray(obj['transforms'], dtype='<f4')
    need(values.shape == (frames * bones, 10) and np.isfinite(values).all(),
         'Finite complete t3/q4/s3 samples required')
    return obj, values.reshape(frames, bones, 10)


def parents_valid(parents):
    need(all(-1 <= p < i for i, p in enumerate(parents)), 'Ordered hierarchy required')


def measure(values, fps):
    d = values - values[0]
    horizontal = np.linalg.norm(d[:, [0, 2]], axis=1)
    at = int(np.argmax(horizontal))
    return dict(first=values[0].tolist(), last=values[-1].tolist(),
                min=values.min(axis=0).tolist(), max=values.max(axis=0).tolist(),
                maxHorizontalDisplacement=float(horizontal[at]), maxFrame=at,
                maxTime=at / fps, maxDelta=d[at].tolist(),
                endHorizontalDisplacement=float(horizontal[-1]), endDelta=d[-1].tolist())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--request', required=True)
    r = u.read(ap.parse_args().request)
    need(r['schema'] == 'EldenNR.CommonHorizontalMotionRemoval.v1', 'Wrong schema')
    pins = [r[k] for k in ('bodySamples', 'worldMetadata', 'targetWorld')]
    meta = u.read(u.pin(r['worldMetadata']))
    need(meta['schema'] == 'EldenNR.UnityTargetWorldFrames.v1'
         and meta['layout'] == 'frame,bone,t3_q4_s3', 'Wrong world-frame contract')
    frames, duration, fps = meta['frames'], meta['duration'], meta['fps']
    names, parents = meta['targetBoneNames'], meta['targetParents']
    need(len(names) == len(parents) and len(set(names)) == len(names), 'Ambiguous body bones')
    parents_valid(parents)
    root = names.index(r['bodyRoot'])
    need(parents[root] >= 0, 'Body common root must have an explicit parent')
    body_obj, before = samples(r['bodySamples'], frames, duration, len(names))
    bw = u.fk(before.astype(float), parents)
    packed = np.frombuffer(u.pin(r['targetWorld']).read_bytes(), dtype='<f4')
    need(packed.size == bw.size and r['targetWorld']['sha256'] == meta['targetSha256'],
         'Pinned body world identity/shape differs')
    world_error = float(np.max(np.abs(packed.reshape(bw.shape) - bw)))
    need(world_error < 3e-6, 'Sampled local body does not match pinned world frames')
    parent_world = bw[:, parents[root]]
    # Fixing local XZ preserves actor-space Y only under this inspected contract.
    need(np.array_equal(parent_world, np.repeat(parent_world[:1], frames, axis=0)),
         'Common-root parent must remain stationary')
    pr = u.matrix(parent_world[:, 3:7])
    need(np.max(np.abs(pr[:, 1] - [0, 1, 0])) < 1e-9
         and np.max(np.abs(pr[:, :, 1] - [0, 1, 0])) < 1e-9,
         'Common-root parent must preserve the vertical axis')

    after = before.copy()
    after[:, root, 0] = before[0, root, 0]
    after[:, root, 2] = before[0, root, 2]
    aw = u.fk(after.astype(float), parents)
    common = bw[:, root, :3] - aw[:, root, :3]
    need(np.max(np.abs(common[:, 1])) < 1e-12, 'Operation would change world Y')
    common[:, 1] = 0
    descendants = []
    for i in range(len(names)):
        p = i
        while p >= 0 and p != root:
            p = parents[p]
        descendants.append(p == root)
    desired = bw.copy()
    desired[:, descendants, :3] -= common[:, None, :]
    correspondence = float(np.max(np.abs(aw - desired)))
    need(correspondence < 3e-6, 'Body subtree is not a pure common translation')
    unselected = [i for i in range(len(names)) if i != root]
    need(exact(before[:, unselected], after[:, unselected])
         and exact(before[:, :, 3:], after[:, :, 3:])
         and exact(before[:, root, 1], after[:, root, 1])
         and exact(before[0], after[0]), 'Body unselected channels changed')
    need(np.max(np.abs(aw[:, root, [0, 2]] - aw[0, root, [0, 2]])) < 1e-12,
         'Corrected common root remains horizontally mobile')
    need(r['attachments'] and len({a['name'] for a in r['attachments']}) == len(r['attachments']),
         'Explicit unique attachments required')
    prepared = []
    for a in r['attachments']:
        need(pathlib.Path(a['name']).name == a['name'] and a['name'] not in ('.', '..'),
             'Attachment output name must be a basename')
        pins.extend((a['samples'], a['bindingRequest']))
        binding = u.read(u.pin(a['bindingRequest']))
        # The original writer request is the immutable identity/hierarchy record.
        need(binding['schema'] == 'EldenNR.SampledAnimationImport.v1'
             and binding['samples']['sha256'] == a['samples']['sha256'], 'Attachment identity differs')
        bones = binding['bones']
        need(len(bones) > 1 and bones[0]['name'] == a['root'] and bones[0]['parent'] == -1
             and sum(b['parent'] == -1 for b in bones) == 1, 'Explicit single attachment root required')
        ap = [b['parent'] for b in bones]
        parents_valid(ap)
        obj, av = samples(a['samples'], frames, duration, len(bones))
        an = av.copy()
        an[:, 0, 0] = (av[:, 0, 0].astype(float) - common[:, 0]).astype('<f4')
        an[:, 0, 2] = (av[:, 0, 2].astype(float) - common[:, 2]).astype('<f4')
        need(exact(av[:, 1:], an[:, 1:]) and exact(av[:, :, 3:], an[:, :, 3:])
             and exact(av[:, 0, 1], an[:, 0, 1]) and exact(av[0], an[0]),
             'Attachment unselected channels changed')
        avw, anw = u.fk(av.astype(float), ap), u.fk(an.astype(float), ap)
        ae = float(np.max(np.abs((avw[:, :, :3] - common[:, None, :]) - anw[:, :, :3])))
        need(ae < 3e-6 and exact(avw[:, :, 3:], anw[:, :, 3:]),
             'Attachment is not the same common translation')
        prepared.append((a['name'], obj, an, dict(name=a['name'], root=a['root'],
                        bones=len(bones), commonPositionError=ae,
                        rootBefore=measure(avw[:, 0, :3], fps),
                        rootAfter=measure(anw[:, 0, :3], fps),
                        allNonRootTracksFloat32Exact=True,
                        allRotationsAndScalesFloat32Exact=True, rootYFloat32Exact=True,
                        firstFrameFloat32Exact=True)))

    out = pathlib.Path(r['output']).resolve()
    need(not out.exists(), 'Fresh output directory required')
    for p in pins:
        u.pin(p)
        need(not u.pin(p).is_relative_to(out), 'Output contains an input')
    out.mkdir(parents=True)
    entries = []
    for name, obj, values in [('body', body_obj, after)] + [p[:3] for p in prepared]:
        result = copy.deepcopy(obj)
        result['transforms'] = values.reshape(-1, 10).tolist()
        path = out / (name + '-samples.json')
        u.save(path, result)
        readback = u.read(path)
        need({k: v for k, v in readback.items() if k != 'transforms'} ==
             {k: v for k, v in obj.items() if k != 'transforms'}
             and exact(np.asarray(readback['transforms']).reshape(values.shape), values),
             'Sampled output readback differs')
        entries.append(dict(name=name, path=str(path), sha256=u.sha(path)))
    for p in pins:
        u.pin(p)
    u.save(out / 'readback.json', dict(schema=r['schema'], status='COMMON_HORIZONTAL_REMOVAL_PASS',
           frames=frames, duration=duration, fps=fps, bodyRoot=r['bodyRoot'],
           bodyRootBefore=measure(bw[:, root, :3], fps),
           bodyRootAfter=measure(aw[:, root, :3], fps),
           commonActorXZ=common.tolist(), bodyWorldInputError=world_error,
           bodySubtreeCorrespondenceError=correspondence,
           bodyAssertions=dict(allNonRootTracksFloat32Exact=True,
               allRotationsAndScalesFloat32Exact=True, rootYFloat32Exact=True,
               firstFrameFloat32Exact=True, onlyChangedChannels=['RootPos.localX', 'RootPos.localZ']),
           attachments=[p[3] for p in prepared], outputs=entries, inputs=pins,
           gameplay='NOT_RUN', limits=['Removes pose-space common horizontal motion only',
               'Does not author source ConfigTranslate or actor extracted motion']))
    print('COMMON_HORIZONTAL_REMOVAL_PASS', frames, len(names), len(prepared))


if __name__ == '__main__':
    main()
