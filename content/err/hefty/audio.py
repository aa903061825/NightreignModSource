"""Hefty pots: the Play_ events their FXRs name but NR's cs_main/cs_smain lack (fxr-sound-bank), copied from vanilla
ER banks by weaponport audio.audio (typed HIRC closure, private nodes, streamed WEMs).

Input hefty/fxr/sounds.json (sound IDs from the PortKit check). Audio IDs use weaponport's block for the pool
(3200000000 + pool: HIRC +0..999, WEM +3000..3999), reserved in Prepare by assemble.py; hefty/reserve-report.json
hands those blocks to audio.audio. Writes hefty/audio/{batch,files,event-reservations,summary}.json.
"""
import json, sys
from pathlib import Path

W = Path(__file__).resolve().parent.parent
H = W / 'hefty'
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))
import core, audio
from knowledge_icons import effective_asset

ROOT = W / 'inputs/base'
POOL = 16400000
A0 = 3200000000 + POOL
BLOCKS = {'private-audio-WwiseHIRC': (A0, A0 + 999), 'private-audio-WEM': (A0 + 3000, A0 + 3999)}


class Shim:
    def __init__(self):
        # ER Play_s000300942 (hefty sleep burst) starts the 300941 flight loop and stops it with Stop_s000300941
        self.work, self.cfg = H, dict(stopEvents={'300942': 300941})

    def run(self, args, label, check=True):
        return core.Batch.run(self, args, label, check)

    def effective(self, rel):
        return ROOT / rel if (ROOT / rel).is_file() else None


(H / 'extra-refs.json').write_text(json.dumps(dict(sounds=[])), encoding='utf-8')
audio.reservations = lambda batch: {k: dict(start=a, end=b) for k,(a,b) in BLOCKS.items()}
audio.audio(Shim())
