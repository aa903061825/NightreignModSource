"""Use one unpacked input tree with PortKit's table and command helpers."""
from pathlib import Path
from core import Batch, ERR

class LocalBatch(Batch):
    def __init__(self, work):
        self.work = Path(work).resolve()
        self.base = self.work / 'base'
        self.layers = [self.base]
        self.task = 'spells'
        from core import load
        self.cfg = load(self.work / 'batch.json')
        self.cfg['sourceRoot'] = str(ERR)
        self.weapons = self.cfg['weapons']
        self.prefix = self.cfg['prefix']
