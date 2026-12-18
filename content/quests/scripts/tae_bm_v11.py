"""Generate staggered hand probes, wave spawns and charge effects in a26/a137."""
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding='utf-8')
W = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(W / 'scripts'))
import rd  # noqa: E402
import wave_events as waves

DUAL_JUMP_ANIMS = {34530, 34540, 34550, 34570}
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()


def classify_v11(member, anim_dict, f0_v3):
    t2_a, t2_b, t96_r, t96_l, meta = waves.classify_events(member, anim_dict, f0_v3)
    aid = anim_dict['ID']
    if member == 'a26.tae' and aid in DUAL_JUMP_ANIMS:
        fR = meta['fR']
        assert fR == 18, (aid, fR)
        t2_b = [
            (*waves.span(fR + 1, 1), waves.DMY_TIP_L, waves.PROBE_L, waves.STATE_L),
            (*waves.span(fR + 3, 1), waves.DMY_TIP_L, waves.PROBE_L, waves.STATE_L),
            (*waves.span(fR + 4, 1), 220, waves.WAVE_L, waves.STATE_L),
        ]
        t96_l = [(*waves.span(1, fR + 7), waves.DMY_BLADE_L, waves.STATE_L)]
        meta['fL_wave'] = fR
        meta['waveL'] = round((fR + 4) / 30, 4)
    return t2_a, t2_b, t96_r, t96_l, meta


def main():
    src, root = rd.head()
    anibnd = rd.eff('chr/c0000.anibnd.dcx', root)
    tp_v3 = json.loads((W / 'data/wave-frames.json').read_text('utf-8-sig'))
    assert tp_v3['anibndSha256'] == sha(anibnd), 'TAE input mismatch'

    src_a26 = W / 'tae-src/a26.tae'
    src_a995 = W / 'tae-src/a995.tae'
    scratch = W / 'tae-work-v11/dump'
    scratch.mkdir(parents=True, exist_ok=True)
    out_dir = W / 'assets/tae-v11'
    out_dir.mkdir(parents=True, exist_ok=True)

    members_out = {}
    events_out = {}

    for member in ('a26.tae', 'a137.tae'):
        m3 = tp_v3['members'][member]
        before_tae = W / 'tae-src' / member
        assert sha(before_tae) == m3['beforeSha256'], member


        before_anims = waves.dump(before_tae, scratch / f'{member}.before.json')
        by_id = {a['ID']: a for a in before_anims}

        target_ids = sorted((int(aid_s), info['f0']) for aid_s, info in tp_v3['events'][member].items())
        g_a, g_b, g_r96, g_l96 = [], [], [], []
        expected_extra = {}
        member_meta = {}
        for aid, f0 in target_ids:
            t2a, t2b, t96r, t96l, meta = classify_v11(member, by_id[aid], f0)
            if t2a: g_a.append((aid, t2a))
            if t2b: g_b.append((aid, t2b))
            if t96r: g_r96.append((aid, t96r))
            if t96l: g_l96.append((aid, t96l))
            want = (
                [(2, s, e, 0, waves.t2_params(d, j, st)) for s, e, d, j, st in (t2a + t2b)]
                + [(96, s, e, 0, waves.t96_params(d, st)) for s, e, d, st in (t96r + t96l)]
            )
            expected_extra[aid] = sorted(want)
            member_meta[str(aid)] = meta

        phases = []
        if g_a: phases.append((src_a26, waves.make_t2_stages(g_a)))
        if g_b: phases.append((src_a26, waves.make_t2_stages(g_b)))
        t96_st = waves.make_t96_stages(g_r96, g_l96)
        if t96_st: phases.append((src_a995, t96_st))

        work = W / 'tae-work-v11' / member.replace('.tae', '')
        work.mkdir(parents=True)
        cur = before_tae
        idx = 0
        for src_tae, stages in phases:
            for ops in stages:
                idx += 1
                pl = {'reportPath': str(work / f'stage{idx}-report.json'), 'preserveExactParameterBytes': True, 'operations': ops}
                if idx == 1:
                    pl['expectedTargetSha256'] = sha(cur)
                if any(o['op'] == 'clone' for o in ops):
                    pl['expectedSourceSha256'] = sha(src_tae)
                (work / f'stage{idx}-plan.json').write_text(json.dumps(pl, indent=1), encoding='utf-8')
                out = work / f'stage{idx}.tae'
                r = subprocess.run([str(waves.EXE), str(cur), str(src_tae), str(work / f'stage{idx}-plan.json'), str(out)], capture_output=True, text=True)
                assert r.returncode == 0, (member, idx, r.stdout[-1500:], r.stderr[-1500:])
                cur = out
        shutil.copyfile(cur, out_dir / member)

        after_anims = waves.dump(out_dir / member, scratch / f'{member}.after.json')
        assert [a['ID'] for a in after_anims] == [a['ID'] for a in before_anims], member

        key = lambda e: (e['Type'], waves.bits(e['StartTime']), waves.bits(e['EndTime']), e['Unk04'], e['RawParameterHex'])
        for b, a in zip(before_anims, after_anims):
            kb, ka = sorted(map(key, b['Events'])), sorted(map(key, a['Events']))
            if b['ID'] not in expected_extra:
                assert kb == ka, (member, b['ID'])
                continue
            extra = list(ka)
            for k in kb:
                extra.remove(k)
            assert sorted(extra) == expected_extra[b['ID']], (member, b['ID'], extra, expected_extra[b['ID']])
            for e in a['Events']:
                if e['Type'] == 96:
                    assert e['Parameters'].get('FFXID') != 475851, (member, b['ID'])

        members_out[member] = {
            'id': m3['id'],
            'fullName': m3['fullName'],
            'beforeSha256': m3['beforeSha256'],
            'afterSha256': sha(out_dir / member),
        }
        events_out[member] = member_meta

    (W / 'data/tae-plan-v11.json').write_text(json.dumps({
        'sourceBase': src['packageId'],
        'anibndSha256': sha(anibnd),
        'v11Notes': 'Dual-wield jump attacks 34530/34540/34550/34570 align L wave to fR=18 (f19/f21 probes -> f22 wave) so landing at f24.5 does not cut off the left-hand wave',
        'members': members_out,
        'events': events_out,
    }, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

    print('Validated wave events for both members')


if __name__ == '__main__':
    main()
