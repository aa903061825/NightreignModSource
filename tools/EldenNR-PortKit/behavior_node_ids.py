"""Node ids of a behaviour graph exactly as nightreign.exe assigns them, and the state machines that share one.

0x15A1170: graph = 1, then a post-order walk over each class's getChildren (flags 8); the counter is stored in 16 bits, so a graph with more than 65536 nodes
gives late nodes the ids of early ones. State machines are looked up by that id (0x15CF43F). When two share it, the engine reads past the other one's transition
list and crashes (TalkOneShot_SM = JointChain_SM, W_Event902xx in the roundtable, nightreign.exe+0x15cf4f6 / +0x15cf722).

Child lists read from the exe: state machine = state generators, state transition effects, wildcard effects (0x15D1C20); modifier generator = generator, modifier
(0x16076A0); modifier list = modifiers (0x15FC630); custom selector = generators (0x1B4D777); manual selector = generators, change effect (0x160671E);
blender / layer / script = children; generator transition effect = its generator (0x1622E60); manual selector effect = its effects (0x1623AC0); others none.

Run it on every changed chr/c0000.behbnd.dcx. 
usage: behavior_node_ids.py <file.hkx | file.behbnd.dcx>...   exit 1 = shared or reserved ids"""
import collections, struct, subprocess, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import havok_tagfile as h

TOOLS = Path(__file__).resolve().parents[1]


class Graph:
    def __init__(self, data):
        self.f = h.Tagfile(data)
        self.fields = {}
        self.number()

    def type(self, i):
        return self.f.items[i][0].name

    def at(self, i, name):
        t, _, off, _ = self.f.items[i]
        if t.index not in self.fields:
            self.fields[t.index] = {n: x for n, _, x, _ in t.all_fields()}
        return off + self.fields[t.index][name]

    def ptr(self, i, name):
        return struct.unpack_from('<Q', self.f.buf, self.at(i, name))[0]

    def array(self, i, name):
        a = self.ptr(i, name)
        if not a:
            return []
        _, _, off, cnt = self.f.items[a]
        return [q for q in struct.unpack_from(f'<{cnt}Q', self.f.buf, off) if q]

    def effects(self, info_array):
        a = self.ptr(info_array, 'transitions') if info_array else 0
        if not a:
            return []
        t, _, off, cnt = self.f.items[a]
        x = self.at(a, 'transition') - off
        found = (struct.unpack_from('<Q', self.f.buf, off + i * t.eff('size') + x)[0] for i in range(cnt))
        return [q for q in found if q]

    def children(self, i):
        k = self.type(i)
        one = lambda *names: [q for q in (self.ptr(i, n) for n in names) if q]
        inner = lambda name: [q for q in (self.ptr(x, 'generator') for x in self.array(i, name)) if q]
        if k == 'hkbStateMachine':
            return inner('states') + [q for x in self.array(i, 'states') for q in self.effects(self.ptr(x, 'transitions'))] + self.effects(self.ptr(i, 'wildcardTransitions'))
        if k == 'hkbModifierGenerator':
            return one('generator', 'modifier')
        if k == 'hkbModifierList':
            return self.array(i, 'modifiers')
        if k == 'CustomManualSelectorGenerator':
            return self.array(i, 'generators')
        if k == 'hkbManualSelectorGenerator':
            return self.array(i, 'generators') + one('generatorChangedTransitionEffect')
        if k == 'hkbBlenderGenerator':
            return inner('children')
        if k == 'hkbLayerGenerator':
            return inner('layers')
        if k == 'hkbScriptGenerator':
            return one('child')
        if k == 'hkbGeneratorTransitionEffect':
            return one('transitionGenerator')
        if k == 'hkbManualSelectorTransitionEffect':
            return self.array(i, 'transitionEffects')
        return []

    def name(self, i):
        t, _, off, _ = self.f.items[i]
        o, ty = {n: (o, ty) for n, _, o, ty in t.all_fields()}['name']
        return self.f.read(ty, off + o)

    def number(self):
        root = self.ptr(next(self.f.find_items('hkbBehaviorGraph')), 'rootGenerator')
        seen, order, stack = {root}, [], [(root, iter(self.children(root)))]
        while stack:
            n, it = stack[-1]
            c = next((x for x in it if x not in seen), None)
            if c is None:
                order.append(n)
                stack.pop()
            else:
                seen.add(c)
                stack.append((c, iter(self.children(c))))
        self.order = order
        self.ids = {n: k + 2 for k, n in enumerate(order)}
        self.machines = [n for n in order if self.type(n) == 'hkbStateMachine']


def report(data):
    g = Graph(data)
    by = collections.defaultdict(list)
    for n in g.machines:
        by[g.ids[n] & 0xffff].append(g.name(n))
    return dict(nodes=len(g.order), machines=len(g.machines),
                shared={f'{k:04X}': v for k, v in by.items() if len(v) > 1},
                reserved={f'{k:04X}': v for k, v in by.items() if k >= 0xfc00 or k < 2})


def graphs(path):
    """(name, bytes) of the behaviour graphs in a .hkx or a behaviour binder"""
    if path.suffix != '.dcx':
        yield path.name, path.read_bytes()
        return
    lib = TOOLS / 'BinderMergeTool/bin/Release/net8.0'
    script = r'''param($f,$o,$lib) $ErrorActionPreference='Stop'
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib\oo2core_9_win64.dll"); [void][Reflection.Assembly]::LoadFrom("$lib\SoulsFormats.dll")
foreach($m in [SoulsFormats.BND4]::Read($f).Files){ if($m.Name -match 'Behaviors'){ [IO.File]::WriteAllBytes("$o\$($m.ID)_$([IO.Path]::GetFileName($m.Name))",[byte[]]$m.Bytes) } }'''
    with tempfile.TemporaryDirectory() as t:
        ps = Path(t) / 'members.ps1'
        ps.write_text(script, encoding='utf-8')
        subprocess.run(['pwsh', '-NoProfile', '-File', str(ps), str(path.resolve()), t, str(lib)], check=True, stdin=subprocess.DEVNULL)
        found = sorted(Path(t).glob('*.hkx'))
        if not found:
            raise SystemExit(f'no behaviour graph in {path}')
        for x in found:
            yield x.name, x.read_bytes()


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    bad = False
    for p in map(Path, sys.argv[1:]):
        for name, data in graphs(p):
            r = report(data)
            fail = bool(r['shared'] or r['reserved'])
            bad |= fail
            print('FAIL' if fail else 'PASS', p, name, r, flush=True)
    sys.exit(bad)
