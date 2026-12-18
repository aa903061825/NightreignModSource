"""Type 2 and 96 event templates, timing rules and dump reader."""
import hashlib
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding='utf-8')
W = Path(__file__).resolve().parents[1]
P = Path(__file__).resolve().parents[3]

EXE = P / 'tools/TaeExactEventEditTool/bin/TaeExactEventEditTool.exe'
DUMP = P / 'tools/EldenNR-TaeEventDumpTool/bin/Release/net8.0/EldenNR-TaeEventDumpTool.exe'
NR_TEMPLATE = P / 'tools/WitchyBND-3.0.1.0/Assets/Templates/TAE.Template.NR.xml'

# Type 2 template (a26.tae 30500)
T2_TMPL = {
    'type': 2,
    'startTimeBits': 1067030938,
    'endTimeBits': 1067310558,
    'unk04': 0,
    'parametersHex': 'DC000000000000002D2300000000A3080000FF00000000000000000000000000',
}
T2_DUMMY0, T2_JUDGE0, T2_STATE0 = 220, 9005, 2211

# Type 96 template (a995.tae 30500) - 475850 ONLY (no 475851 startup flash)
T96_AURA = {
    'type': 96,
    'startTimeBits': 1023969417,   # f1.0
    'endTimeBits': 1074510780,     # f65.5
    'unk04': 0,
    'parametersHex': 'CA4207003C280000FFFFFFFF0001010000000000000000000000000000000000',
}
FFX_AURA = 475850
DMY_BLADE_R, DMY_BLADE_L = 10300, 20300
DMY_TIP_R, DMY_TIP_L = 10120, 20120

SLASH, THRUST = 2411, 2412
STATE_R, STATE_L = 2413, 2414
PROBE_R, WAVE_R, BEAM_R = 9761, 9762, 9763
PROBE_L, WAVE_L = 9764, 9765

sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
bits = lambda f: struct.unpack('<i', struct.pack('<f', f))[0]
span = lambda f_start, n_frames: (bits(f_start / 30), bits((f_start + n_frames) / 30))


def t2_params(dummy, judge, state):
    b = bytearray(bytes.fromhex(T2_TMPL['parametersHex']))
    struct.pack_into('<i', b, 0, dummy)
    struct.pack_into('<i', b, 8, judge)
    struct.pack_into('<h', b, 14, state)
    return b.hex().upper()


def t96_params(dummy, state):
    b = bytearray(bytes.fromhex(T96_AURA['parametersHex']))
    struct.pack_into('<i', b, 0, FFX_AURA)
    struct.pack_into('<i', b, 4, dummy)
    struct.pack_into('<i', b, 16, state)
    return b.hex().upper()


def classify_events(member, anim_dict, f0_v3):
    """Returns (t2_group_a, t2_group_b, t96_right, t96_left, meta) for one animation.
    Each t2 entry is (sBits, eBits, dummy, judge, state).
    Each t96 entry is (sBits, eBits, dummy, state).
    """
    aid = anim_dict['ID']
    t2_a, t2_b, t96_r, t96_l = [], [], [], []
    meta = {'f0': f0_v3}

    if member == 'a26.tae' and 34000 <= aid < 35000:
        # Dual-wield L1: separate R (Source=1, judge>=800) and L (Source=2, judge>=800) waves
        t1s = [e for e in anim_dict['Events'] if e['Type'] == 1]
        r_starts = [round(e['StartTime'] * 30) for e in t1s if e['Parameters'].get('Source') == 1 and (e['Parameters'].get('BehaviorJudgeID') or 0) >= 800]
        l_starts = [round(e['StartTime'] * 30) for e in t1s if e['Parameters'].get('Source') == 2 and (e['Parameters'].get('BehaviorJudgeID') or 0) >= 800]
        assert r_starts and l_starts, (aid, t1s)
        fR, fL = min(r_starts), min(l_starts)
        t2_a = [
            (*span(fR + 1, 1), DMY_TIP_R, PROBE_R, STATE_R),
            (*span(fR + 3, 1), DMY_TIP_R, PROBE_R, STATE_R),
            (*span(fR + 4, 1), 220, WAVE_R, STATE_R),
        ]
        t2_b = [
            (*span(fL + 1, 1), DMY_TIP_L, PROBE_L, STATE_L),
            (*span(fL + 3, 1), DMY_TIP_L, PROBE_L, STATE_L),
            (*span(fL + 4, 1), 220, WAVE_L, STATE_L),
        ]
        t96_r = [(*span(1 if fR > 0 else 0, (fR + 7) if fR > 0 else 35), DMY_BLADE_R, STATE_R)]
        t96_l = [(*span(1 if fL > 0 else 0, (fL + 7) if fL > 0 else 35), DMY_BLADE_L, STATE_L)]
        meta.update(mode='dual', fR=fR, fL=fL, waveR=round((fR + 4) / 30, 4), waveL=round((fL + 4) / 30, 4))
    elif member == 'a137.tae' and 35000 <= aid < 36000:
        # Left-hand 1H R1
        t2_b = [
            (*span(f0_v3 + 1, 1), DMY_TIP_L, PROBE_L, STATE_L),
            (*span(f0_v3 + 3, 1), DMY_TIP_L, PROBE_L, STATE_L),
            (*span(f0_v3 + 4, 1), 220, WAVE_L, STATE_L),
        ]
        t96_l = [(*span(1, f0_v3 + 7), DMY_BLADE_L, STATE_L)]
        meta.update(mode='left1h', waveL=round((f0_v3 + 4) / 30, 4))
    else:
        # Standard 1H right (30xxx/31xxx) or 2H (32xxx/33xxx)
        t2_a = [
            (*span(f0_v3 + 1, 1), DMY_TIP_R, PROBE_R, SLASH),
            (*span(f0_v3 + 3, 1), DMY_TIP_R, PROBE_R, SLASH),
            (*span(f0_v3 + 4, 1), 220, WAVE_R, SLASH),
            (*span(f0_v3 + 4, 2), 220, BEAM_R, THRUST),
        ]
        aura_span = span(1 if f0_v3 > 0 else 0, (f0_v3 + 7) if f0_v3 > 0 else 35)
        t96_r = [(*aura_span, DMY_BLADE_R, STATE_R)]
        if 32000 <= aid < 34000:
            t96_l = [(*aura_span, DMY_BLADE_L, STATE_L)]
            meta.update(mode='2h', waveAt=round((f0_v3 + 4) / 30, 4))
        else:
            assert 30000 <= aid < 32000, (member, aid)
            meta.update(mode='right1h', waveAt=round((f0_v3 + 4) / 30, 4))
    return t2_a, t2_b, t96_r, t96_l, meta


def make_t2_stages(items):
    """items: [(aid, [(s, e, dummy, judge, state), ...])] -> 4 stages."""
    st = [[], [], [], []]
    for aid, evs in items:
        for s, e, dummy, judge, state in evs:
            m0 = {'type': 2, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0}
            st[0].append({'op': 'clone', 'targetAnimation': aid, 'sourceAnimation': 30500, 'match': T2_TMPL,
                          'startTimeBits': s, 'endTimeBits': e, 'groupMode': 'clone-source'})
            st[1].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 8, 'expected': T2_JUDGE0, 'value': judge,
                          'match': m0 | {'parametersHex': t2_params(T2_DUMMY0, T2_JUDGE0, T2_STATE0)}})
            st[2].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 12, 'expected': T2_STATE0 << 16, 'value': state << 16,
                          'match': m0 | {'parametersHex': t2_params(T2_DUMMY0, judge, T2_STATE0)}})
            if dummy != T2_DUMMY0:
                st[3].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 0, 'expected': T2_DUMMY0, 'value': dummy,
                              'match': m0 | {'parametersHex': t2_params(T2_DUMMY0, judge, state)}})
    return [x for x in st if x]


def make_t96_stages(r_items, l_items):
    """r_items/l_items: [(aid, [(s, e, dummy, state), ...])] -> up to 5 stages (475850 only)."""
    s1, s2, s3, s4, s5 = [], [], [], [], []
    for aid, evs in r_items:
        for s, e, dummy, state in evs:
            assert dummy == DMY_BLADE_R and state == STATE_R
            m0 = {'type': 96, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0}
            s1.append({'op': 'clone', 'targetAnimation': aid, 'sourceAnimation': 30500, 'match': T96_AURA,
                       'startTimeBits': s, 'endTimeBits': e, 'groupMode': 'clone-source'})
            s2.append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 16, 'expected': 0, 'value': STATE_R,
                       'match': m0 | {'parametersHex': t96_params(DMY_BLADE_R, 0)}})
    for aid, evs in l_items:
        for s, e, dummy, state in evs:
            assert dummy == DMY_BLADE_L and state == STATE_L
            m0 = {'type': 96, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0}
            s3.append({'op': 'clone', 'targetAnimation': aid, 'sourceAnimation': 30500, 'match': T96_AURA,
                       'startTimeBits': s, 'endTimeBits': e, 'groupMode': 'clone-source'})
            s4.append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 16, 'expected': 0, 'value': STATE_L,
                       'match': m0 | {'parametersHex': t96_params(DMY_BLADE_R, 0)}})
            s5.append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 4, 'expected': DMY_BLADE_R, 'value': DMY_BLADE_L,
                       'match': m0 | {'parametersHex': t96_params(DMY_BLADE_R, STATE_L)}})
    return [x for x in (s1, s2, s3, s4, s5) if x]


def dump(tae, out):
    r = subprocess.run([str(DUMP), 'tae', str(tae), str(NR_TEMPLATE), str(out)], capture_output=True, text=True)
    assert r.returncode == 0, (tae, r.stdout[-800:], r.stderr[-800:])
    return json.loads(Path(out).read_text('utf-8-sig'))['Tae']['Animations']
